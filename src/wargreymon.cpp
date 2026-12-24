#include "character.h"
#include "terrain.h"
#include <cmath>
#include <string>

// WarGreymon V13. The arena owns input buffering, jumping, stamina and damage feedback.
// Atlases retain their original (160,224) foot anchor and right-facing artwork.
namespace {
constexpr float Ground = 242, Foot = 22; // Ground is the pier. Levels answer through terrain().
constexpr float ClawHeight = 30, CrushHeight = 34, TauntHeight = 64; // Reach above and below, in levels
constexpr float Scale = .4f, PreviewScale = Scale / 1.25f;
constexpr float DashLength = .38f, DashDistance = 170*PreviewScale;
constexpr float ShieldPlant = .18f;
constexpr float FieldOpen = .27f, FieldClose = 2.47f, FieldEnd = 2.8f;
constexpr float FieldRadius = 300*PreviewScale, FieldHeight = 268*PreviewScale;
constexpr float GaiaRelease=51.f/24, GaiaImpact=2.55f, GaiaLength=4;
constexpr float HurtLength=.28f;
constexpr float WalkCycle=.6f, WalkSpeed=110.f; // Match the unguarded speed in movePlayer().
constexpr int ClawDamage = 30, CrushDamage = 45, GaiaDamage = 120;
constexpr float FieldCD = 10, CrushCD = 6, TauntCD = 8, GaiaCD = 35;
constexpr float CrushLaunch=.36f, CrushTravel=.88f, WallHold=.22f;
constexpr float ResistanceDuration=2.5f;
constexpr float TauntDuration = 2.5f, TauntRadius = 390*PreviewScale;

float unit(float t) { return std::max(0.f,std::min(1.f,t)); }
float smooth(float t) { t=unit(t); return t*t*(3-2*t); }
float mix(float a,float b,float t) { return a+(b-a)*t; }

enum Action {
    Idle, Walk, Jump, Fall, Dash, Attack, Block, Parry, Shield, Crush, Taunt,
    Gaia, Hurt, Death, Revive, Land, StartWalk, StopWalk, ActionCount
};
struct Clip { const char* name; float times[6]; };
// V4 movement and V10/11/13 combat use four atlas cells per key interval.
// The jump sheet includes the descent and landing poses. Shield and Gaia use separate effect timelines.
constexpr Clip clips[] = {
    {"idle", {}},
    {"walk", {.10f,.10f,.10f,.10f,.10f,.10f}},
    {"jump", {.07f,.07f,.08f,.08f,.08f,.08f}},
    {nullptr, {}},
    {"dash", {.05f,.05f,.065f,.065f,.07f,.08f}},
    {"attack", {.09f,.12f,.09f,.10f,.13f,.12f}},
    {"block", {}},
    {"parry", {.05f,.055f,.05f,.07f,.075f,.09f}},
    {nullptr, {}},
    {"skill2_shield_crush", {.09f,.13f,.14f,.17f,.23f,.49f}},
    {"skill3_taunt", {.10f,.12f,.13f,.30f,.21f,.18f}},
    {nullptr, {}},
    {nullptr, {}}, // Directional recoil uses the resting body and the shield independently.
    {"death", {.10f,.12f,.14f,.16f,.16f,.20f}},
    {"revive", {.18f,.16f,.16f,.14f,.12f,.12f}},
    {nullptr, {}},
    {"idle_to_walk", {}}, {"walk_to_idle", {}}
};
static_assert(sizeof(clips)/sizeof(Clip)==ActionCount,"Missing WarGreymon animation");

// Articulate the original idle and airborne sprites without changing the shared atlases.
// The local pivot coordinates below are in the 384x256 source cell.
struct CastingRig {
    Texture2D torso{}, gear{}, armor{};
    void split(Texture2D sheet,int cell,Vector2* outline,int count,bool airborne) {
        if (!sheet.id) return;
        Image atlas=LoadImageFromTexture(sheet);
        if (!atlas.data) return;
        Image body=ImageFromImage(atlas,{cell*384.f+60,74,200,156});
        UnloadImage(atlas);
        separate(body,outline,count,airborne);
    }
    // Takes ownership of the cropped body, keeping the same pivots across layers.
    void separate(Image body,Vector2* outline,int count,bool airborne=false) {
        if (!body.data) return;
        Image piece=GenImageColor(200,156,BLANK);
        for (int y=0;y<156;y++) for (int x=0;x<200;x++) {
            Vector2 point{x+60.5f,y+74.5f};
            bool arm=airborne && CheckCollisionPointPoly(point,outline,count);
            bool shield=airborne ? point.x>=188 && point.y>=126 && point.x+point.y>=344 &&
                                      point.y<point.x-29 :
                                   CheckCollisionPointPoly(point,outline,count);
            if (!arm && !shield) continue;
            if (arm || !airborne) ImageDrawPixel(&piece,x,y,GetImageColor(body,x,y));
            ImageDrawPixel(&body,x,y,BLANK);
        }
        // Cut an armor plate from the same gold bracer to cap the articulated joints.
        if (airborne) {
            Image cap=GenImageColor(42,36,BLANK);
            for (int y=0;y<36;++y) for (int x=0;x<42;++x) {
                float u=(x-20.5f)/21, v=(y-17.5f)/18;
                if (u*u+v*v>1) continue;
                // Sample only the sloping band of gold above the three silver claws.
                Color c=GetImageColor(piece,53+x*2/3,74+y/3-x/4);
                float r2=u*u+v*v;
                if (c.a<100 || r2>.79f) c={32,17,22,255};
                else if (v>.42f-.26f*u || r2>.65f) c=ColorTint(c,{165,108,92,255});
                else if (v<-.42f && u<.3f) c=ColorLerp(c,{255,228,138,255},.38f);
                ImageDrawPixel(&cap,x,y,c);
            }
            armor=LoadTextureFromImage(cap);
            UnloadImage(cap);
        }
        torso=LoadTextureFromImage(body);
        gear=LoadTextureFromImage(piece);
        UnloadImage(body);
        UnloadImage(piece);
    }
    ~CastingRig() {
        if (torso.id) UnloadTexture(torso);
        if (gear.id) UnloadTexture(gear);
        if (armor.id) UnloadTexture(armor);
    }
    void body(float x,float y,int dir,float lean=0,Color tint=WHITE) const {
        // Pivot the upper body at the hips. Both feet stay on the deck during a hit.
        if (lean==0) {
            DrawTexturePro(torso,{0,0,dir*200.f,156},
                           {x-100*Scale,y-150*Scale,200*Scale,156*Scale},{0,0},0,tint);
            return;
        }
        // Trim the tail tip from the foot layer, so it only moves with the torso.
        DrawTexturePro(torso,{33,125,dir*167.f,31},
                       {x-(dir>0?67:100)*Scale,y-25*Scale,167*Scale,31*Scale},{0,0},0,tint);
        DrawTexturePro(torso,{0,0,dir*200.f,134},
                       {x,y-21*Scale,200*Scale,134*Scale},{100*Scale,129*Scale},lean,tint);
    }
    void joint(Vector2 at,Vector2 pivot,float angle,int dir,Color color=WHITE,float size=1) const {
        float scale=Scale*size;
        Vector2 anchor{(dir>0?pivot.x-60:260-pivot.x)*scale,(pivot.y-74)*scale};
        DrawTexturePro(gear,{0,0,200.f*dir,156},{at.x,at.y,200*scale,156*scale},
                       anchor,angle*dir,color);
    }
};

void upperArm(Texture2D plate,Vector2 shoulder,Vector2 elbow,Vector2 wrist,int dir) {
    // The dark flexible suit shows between overlapping plates of the upper arm and cuff.
    auto segment=[&](Vector2 a,Vector2 b,float width) {
        float angle=std::atan2(b.y-a.y,b.x-a.x)*RAD2DEG;
        DrawLineEx(a,b,width,{27,16,22,255});
        DrawLineEx(a,b,width*.74f,{51,45,55,255});
        DrawLineEx(a,b,width*.38f,{105,88,79,255});
        float length=std::hypot(b.x-a.x,b.y-a.y);
        DrawTexturePro(plate,{0,0,42,dir*36.f},{a.x,a.y,length*.78f+5,width+1},
                       {3,width/2},angle,WHITE);
    };
    segment(shoulder,elbow,10);
    DrawCircleV(elbow,5,{27,16,22,255});
    segment(elbow,wrist,11);
    DrawTexturePro(plate,{0,0,42.f*dir,36},{elbow.x,elbow.y,12,10},{6,5},0,WHITE);
}

struct Art {
    CastingRig raised, casting, bracing;
    Texture2D poses[ActionCount]{}, gaia[3]{};
    Texture2D claw{}, shield{}, projectile{}, wave{}, mark{}, shock{};

    Color flashes[96]{};
    Texture2D guardStride{};

    // Keep the walk cycle intact for normal movement. On the guard copy,
    // remove the swinging shield so we can raise it independently of the feet.
    void prepareGuardStride() {
        if (!poses[Walk].id || !raised.gear.id || !casting.armor.id) return;
        Image sheet=LoadImageFromTexture(poses[Walk]);
        if (!sheet.data) return;
        for (int n=0;n<24;++n) {
            int ox=n%6*384, oy=n/6*256;
            // The raised front boot crosses this region on the first step.
            for (int y=124;y<212;++y) {
                int edge=(n>=3 && n<=6 && y>=191)?27:12;
                int left=std::max(187,std::max(346-y,y+edge));
                ImageDrawRectangle(&sheet,ox+left,oy+y,256-left,1,BLANK);
            }
        }
        guardStride=LoadTextureFromImage(sheet);
        UnloadImage(sheet);
    }

    static std::string path(const std::string& name) {
        return std::string(GetApplicationDirectory())+"resources/wargreymon/"+name+".png";
    }
    // The 400x300 cells contain a translucent matte. Undo its alpha compositing
    // once at load time so the travelling orb and take-off ring can overlap freely.
    Texture2D loadGaia(int page) {
        Image sheet=LoadImage(path("vfx/gaia_0"+std::to_string(page)).c_str());
        if (!sheet.data) return {};
        if (sheet.width!=3200 || sheet.height!=1200) {
            UnloadImage(sheet);
            return {};
        }
        ImageFormat(&sheet,PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        auto pixels=static_cast<Color*>(sheet.data);
        for (int i=0;i<32;++i) {
            Color* cell=pixels+(i/8)*300*sheet.width+(i%8)*400;
            const Color bg=cell[0];
            // Keep the two bright impact flashes as a single screen-wide layer.
            if (bg.r>150) flashes[page*32+i]=bg;
            for (int y=0;y<300;++y) for (int x=0;x<400;++x) {
                Color& p=cell[y*sheet.width+x];
                if (p.a<=bg.a) { p=BLANK; continue; }
                float alpha=(p.a-bg.a)/float(255-bg.a);
                float weight=(1-alpha)*bg.a/(255*alpha);
                auto unmix=[&](int c,int base) {
                    return (unsigned char)std::max(0.f,std::min(255.f,c+(c-base)*weight+.5f));
                };
                // Feather the outer glow where the original atlas cuts it off.
                int edge=std::min(std::min(x,399-x),std::min(y,299-y));
                p={unmix(p.r,bg.r),unmix(p.g,bg.g),unmix(p.b,bg.b),
                   (unsigned char)(255*alpha*smooth(edge/16.f)+.5f)};
            }
        }
        Texture2D texture=LoadTextureFromImage(sheet);
        UnloadImage(sheet);
        return texture;
    }
    static Texture2D load(const std::string& name, int filter=TEXTURE_FILTER_POINT) {
        Texture2D t=LoadTexture(path(name).c_str());
        if (t.id) SetTextureFilter(t,filter);
        return t;
    }
    Art() {
        for (int i=0;i<ActionCount;i++)
            if (clips[i].name) poses[i]=load(std::string("animations/")+clips[i].name);
        Vector2 shieldEdge[]={{210,144},{257,144},{257,214},{238,213},{214,191},{194,169},{199,154}};
        Vector2 clawEdge[]={{108,152},{120,138},{133,139},{155,150},{160,170},
                            {150,165},{149,177},{139,172},{136,181},{118,174},{109,166}};
        raised.split(poses[Idle],0,shieldEdge,sizeof(shieldEdge)/sizeof(Vector2),false);
        // Separate the free gauntlet for Q only. Hurt keeps the intact idle arm.
        Vector2 gauntlet[]={{98,167},{110,155},{123,154},{137,161},{144,177},
                            {144,195},{137,191},{132,198},{116,199},{104,188}};
        if (raised.torso.id)
            bracing.separate(LoadImageFromTexture(raised.torso),gauntlet,sizeof(gauntlet)/sizeof(Vector2));
        casting.split(poses[Jump],3,clawEdge,sizeof(clawEdge)/sizeof(Vector2),true);
        prepareGuardStride();
        for (int i=0;i<3;i++) gaia[i]=loadGaia(i);
        claw=load("vfx/claw_slash_static");
        shield=load("vfx/team_shield_v11",TEXTURE_FILTER_BILINEAR);
        projectile=load("vfx/shield_projectile_static");
        wave=load("vfx/shield_wave_static");
        mark=load("vfx/taunt_marker_static");
        shock=load("vfx/ground_shockwave_static");
    }
    Art(const Art&)=delete;
    Art& operator=(const Art&)=delete;
    ~Art() {
        for (auto t:poses) if (t.id) UnloadTexture(t);
        for (auto t:gaia) if (t.id) UnloadTexture(t);
        for (auto t:{claw,shield,projectile,wave,mark,shock,guardStride}) if (t.id) UnloadTexture(t);
    }
    static void frame(Texture2D sheet,int cell,float x,float y,int dir) {
        Rectangle src{float(cell%6*384),float(cell/6*256),dir*384.f,256};
        Rectangle dst{x-(dir>0?160:224)*Scale,y-224*Scale,384*Scale,256*Scale};
        DrawTexturePro(sheet,src,dst,{0,0},0,WHITE);
    }
    void body(Action pose,int cell,float x,float y,int dir) const {
        frame(poses[pose],cell,x,y,dir);
    }
};

void effect(Texture2D tex,float x,float y,float w,float h,float alpha,int dir=1) {
    if (alpha<=0) return;
    DrawTexturePro(tex,{0,0,float(dir*tex.width),float(tex.height)},
                   {x-w/2,y-h/2,w,h},{0,0},0,Fade(WHITE,unit(alpha)));
}

float crushSize(float q) { return mix(125,260,smooth(q/.24f))*PreviewScale; }
float tauntProgress(float t) { return unit((t-.25f)/.77f); }

class WarGreymon final : public Character {
    Art art;
    Action state=Idle, transition=Idle;
    int facing=1, seenHurts=-1, stride=0;
    float age=0, blendTime=0, guard=0, previousPerfect=0;
    float guardWalkTime=-1; // Negative while the feet are planted.
    float startX=0, lastX=Player{}.position.x;
    int hitSide=1;
    size_t gaiaTarget=0;
    float aimX=0, launchX=0, startY=Ground, aimY=Ground;
    bool havePosition=false, queued=false;
    std::vector<bool> struck;
    float resistance=0;
    struct Wave {
        float origin=0, age=-1;
        int dir=1;
        std::vector<size_t> caught;
        float y=Ground, room=0; // Height, and the distance to the wall
        float progress() const { return unit(age/CrushTravel); }
        float distance() const { return room; }
        float offset() const {
            // Keep the original travel on short casts and extend it to the far wall on long casts.
            return mix(80*PreviewScale,std::max(distance(),840*PreviewScale),progress());
        }
    } wave;
    struct ReturnShot {
        Vector2 pos,velocity;
        int damage;
    };
    std::vector<ReturnShot> returns;
    ReturnShot pending{};
    bool waitingForRelease=false, raising=false;
    // Taunted opponents approach the tank even after the shout animation ends.
    struct Target { size_t index; float remaining; };
    std::vector<Target> targets;

    void enter(Action next) {
        if (next==Block) guardWalkTime=state==Walk?std::fmod(age,WalkCycle):-1.f;
        blendTime=0;
        if ((state==Idle && next==Walk) || (state==Walk && next==Idle)) {
            transition=next==Walk?StartWalk:StopWalk;
            stride=state==Walk?int(age*10)%6:0;
            blendTime=.10f;
        }
        state=next;
        age=0;
        guard=0;
        queued=false;
        struck.clear();
    }
    bool freeMove() const {
        return state==Idle || state==Walk || state==Jump || state==Fall || state==Land;
    }
    void locomotion(const Player& p,bool moving) {
        Action next=moving?Walk:Idle;
        if (!terrain().onGround(p)) next=p.verticalSpeed<0?Jump:Fall;
        else if (state==Jump || state==Fall || (state==Land && age<.14f)) next=Land;
        if (next!=state) enter(next);
    }
    static void damage(Enemy& e,int amount) { e.hp=std::max(0,e.hp-amount); }

    void protect(Player& tank) const {
        // One update of protection, refreshed only while feet stay inside the dome.
        auto cover=[&](Player& ally) {
            float dx=(ally.position.x-tank.position.x)/FieldRadius;
            float dy=(tank.position.y-ally.position.y)/FieldHeight;
            if (ally.hp>0 && dy>=-.06f && dx*dx+dy*dy<=1)
                ally.invulnerable=std::max(ally.invulnerable,.04f);
        };
        cover(tank);
        for (auto* ally:tank.teammates) if (ally && ally!=&tank) cover(*ally);
    }

    void advanceTaunt(const Player& p,std::vector<Enemy>& enemies,float dt) {
        for (Target& entry:targets) {
            entry.remaining-=dt;
            if (entry.remaining<=0 || entry.index>=enemies.size()) { entry.remaining=0; continue; }
            Enemy& e=enemies[entry.index];
            if (e.hp<=0 || e.platform!=0) { entry.remaining=0; continue; }
            float dx=p.position.x-e.x;
            // The arena already walks melee enemies at 40 units/s. R draws in ranged enemies too.
            float speed=e.archer?64.f:24.f;
            if (std::abs(dx)>26 && e.windup<=0 && e.forcedMoveTime<=0)
                e.x+=(dx>0?1:-1)*std::min(std::abs(dx)-26,speed*dt*e.effect.speed);
        }
        targets.erase(std::remove_if(targets.begin(),targets.end(),
            [](const Target& entry){return entry.remaining<=0;}),targets.end());
    }

    void pushWave(std::vector<Enemy>& enemies,float dt) {
        if (wave.age<0) return;
        wave.age+=dt;
        float front=wave.offset()+.45f*crushSize(wave.progress());
        auto& caught=wave.caught;
        for (size_t i=0;i<enemies.size();++i) {
            Enemy& e=enemies[i];
            float ahead=(e.x-wave.origin)*wave.dir;
            if (e.hp<=0 || e.platform!=0 || ahead<-8 || ahead>front+9 ||
                !terrain().canHit({wave.origin,wave.y},i,CrushHeight) ||
                std::find(caught.begin(),caught.end(),i)!=caught.end()) continue;
            damage(e,CrushDamage);
            caught.push_back(i);
        }
        // Newly contacted enemies form the leading edge. Pack the rest inward from the wall.
        float limit=wave.distance();
        float leader=front;
        for (auto it=caught.rbegin();it!=caught.rend();++it) {
            if (*it>=enemies.size()) continue;
            Enemy& e=enemies[*it];
            if (e.hp<=0 || e.platform!=0 || e.boss) continue;
            float ahead=(e.x-wave.origin)*wave.dir;
            float offset=std::min(limit,std::max(ahead,leader));
            leader=offset-20;
            e.x=wave.origin+offset*wave.dir;
            e.windup=0;
            e.forcedMoveTime=offset>=limit?WallHold:.06f;
            limit=std::max(0.f,limit-20);
        }
        if (wave.age>=CrushTravel || terrain().solid({wave.origin+wave.dir*wave.offset(),wave.y})) wave.age=-1;
    }

    void advanceReturns(const Player& p,std::vector<Enemy>& enemies,float dt) {
        if (waitingForRelease) {
            if (p.blocking || p.guardTime>=GuardHoldTime || p.dodging()) waitingForRelease=false;
            else if (!IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) {
                returns.push_back(pending);
                waitingForRelease=false;
            }
        }
        if (dt<=0) return;
        for (ReturnShot& shot:returns) {
            Vector2 from=shot.pos;
            shot.pos.x+=shot.velocity.x*dt;
            shot.pos.y+=shot.velocity.y*dt;
            Enemy* nearest=nullptr;
            for (size_t i=0;i<enemies.size();++i) {
                Enemy& e=enemies[i];
                if (e.hp<=0 || e.platform!=0 ||
                    !CheckCollisionCircleLine({e.x,terrain().enemyY(i)+5},12,from,shot.pos)) continue;
                if (!nearest || (e.x-nearest->x)*shot.velocity.x<0) nearest=&e;
            }
            if (nearest) { damage(*nearest,shot.damage); shot.damage=0; }
        }
        returns.erase(std::remove_if(returns.begin(),returns.end(),[](const ReturnShot& shot) {
            return !shot.damage || terrain().outside(shot.pos);
        }),returns.end());
    }

    void resolve(Player& p,std::vector<Enemy>& enemies,float previous) {
        if (state==Shield && age>=FieldOpen && age<FieldClose) protect(p);
        if (state==Gaia && previous<GaiaImpact && age>=GaiaImpact) {
            for (size_t i=0;i<enemies.size();++i)
                if (enemies[i].hp>0 && enemies[i].platform==0 && terrain().inView(i)) damage(enemies[i],GaiaDamage);
            return;
        }
        if (state!=Attack && state!=Taunt) return;
        struck.resize(enemies.size(),false);
        for (size_t i=0;i<enemies.size();i++) {
            Enemy& e=enemies[i];
            if (struck[i] || e.hp<=0 || e.platform!=0) continue;
            float ahead=(e.x-p.position.x)*facing;
            if (state==Attack) {
                if (age<.30f || previous>=.56f || ahead<-8 || ahead>60 ||
                    !terrain().canHit(p.position,i,ClawHeight)) continue;
                damage(e,ClawDamage);
            } else {
                float radius=mix(40*PreviewScale,TauntRadius,smooth(tauntProgress(age)));
                if (age<.25f || std::abs(ahead)>radius || e.boss ||
                    !terrain().canHit(p.position,i,TauntHeight)) continue;
                e.windup=0;
                e.cooldown=std::max(e.cooldown,.65f);
                targets.push_back({i,TauntDuration});
            }
            struck[i]=true;
        }
    }

    // Keep the original target through the jump, even when another enemy moves closer.
    // Respawns reuse enemy slots, so discard a dead target as soon as it disappears.
    void trackGaia(const std::vector<Enemy>& enemies,bool acquire) {
        auto valid=[&](size_t i) {
            return i<enemies.size() && enemies[i].hp>0 && enemies[i].platform==0 && terrain().inView(i);
        };
        if (acquire || !valid(gaiaTarget)) {
            gaiaTarget=enemies.size();
            for (size_t i=0;i<enemies.size();++i)
                if (valid(i) && (!valid(gaiaTarget) ||
                    std::abs(enemies[i].x-startX)<std::abs(enemies[gaiaTarget].x-startX)))
                    gaiaTarget=i;
        }
        if (valid(gaiaTarget)) { aimX=enemies[gaiaTarget].x; aimY=terrain().enemyY(gaiaTarget); }
        else if (acquire) { aimX=terrain().reach({startX,startY},startX+facing*125); aimY=startY; }
    }

    void gaiaMotion(Player& p,const std::vector<Enemy>& enemies,float previous) {
        if (previous==0) {
            trackGaia(enemies,true);
            if (aimX!=startX) facing=aimX>startX?1:-1;
            // Leave clearance for the raised arms and energy ball along either screen edge.
            const Rectangle view=terrain().view();
            launchX=std::max(view.x+80,std::min(view.x+view.width-80,startX-facing*22));
            launchX=terrain().reach({startX,startY},launchX);
        } else if (previous<GaiaImpact) trackGaia(enemies,false);
        float rise=unit((age-.36f)/.66f), land=smooth((age-2.62f)/1.03f);
        float lift=(1-(1-rise)*(1-rise))*(1-land);
        float bob=2.2f*std::sin((age-1.02f)*7)*smooth((age-1.02f)/.18f)*(1-land);
        p.position={mix(startX,launchX,lift),startY-75*lift-bob};
        p.facing=facing;
        p.verticalSpeed=0;
        p.invulnerable=std::max(p.invulnerable,.04f);
    }

    void chooseAction(Player& p,bool moving) {
        bool perfect=p.perfectTime>previousPerfect;
        previousPerfect=p.perfectTime;
        bool hit=seenHurts>=0 && p.hurtHits!=seenHurts;
        seenHurts=p.hurtHits;
        if (hit) { raising=false; if (state!=Hurt) enter(Hurt); }
        if (state==Gaia || state==Revive || state==Dash) return;
        if (p.dodging()) {
            facing=p.facing;
            startX=havePosition?terrain().previousX(lastX):p.position.x;
            raising=false;
            enter(Dash);
            p.dash.start(DashLength);
            return;
        }
        // Begin lifting on press. Holding continues that same motion without a pose reset.
        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) && p.parryTime>0) raising=true;
        if (p.blocking) raising=false;
        if (raising && !IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) {
            raising=false;
            enter(Parry);
            return;
        }
        if (raising && p.guardTime>=GuardHoldTime) raising=false;
        if (perfect && !raising && !p.blocking && state!=Parry) {
            enter(Parry);
            return;
        }
        if (raising || (p.blocking && p.perfectTime<=0)) {
            if (state!=Block) enter(Block);
            return;
        }
        if (state==Hurt && !p.staggered() && (moving || p.attackPressed)) enter(Idle);
        if (state==Attack && p.attackPressed) queued=true;
        if (!freeMove() || p.staggered()) return;
        locomotion(p,moving);
        if (!terrain().onGround(p)) return;
        facing=p.facing;
        if (p.attackPressed) enter(Attack);
        else if (IsKeyPressed(KEY_Q) && p.skills[SkillQ].ready()) {
            enter(Shield);
            p.skills[SkillQ].start(FieldCD);
        } else if (IsKeyPressed(KEY_E) && p.skills[SkillE].ready()) {
            enter(Crush);
            p.skills[SkillE].start(CrushCD);
        } else if (IsKeyPressed(KEY_R) && p.skills[SkillR].ready()) {
            enter(Taunt);
            resistance=ResistanceDuration;
            p.skills[SkillR].start(TauntCD);
        } else if (IsKeyPressed(KEY_F) && p.skills[Ultimate].ready()) {
            enter(Gaia);
            startX=p.position.x;
            startY=p.position.y;
            p.skills[Ultimate].start(GaiaCD);
        }
    }

    // Convert the authored six-key timeline to a cell in the interpolated atlas.
    int cell() const {
        if (state==Idle) return int(age*24)%48;
        if (state==Block) return int(smooth(guard)*12+.5f);
        const Clip& clip=clips[state];
        float t=state==Walk?std::fmod(age,WalkCycle):age;
        for (int k=0;k<6;k++) {
            if (state==Jump && k==3) return 12;
            if (t<clip.times[k]) {
                int index=k*4+std::min(3,int(4*t/clip.times[k]));
                return state>=Attack?std::min(index,20):index;
            }
            t-=clip.times[k];
        }
        return state<=Dash?23:20;
    }
    bool finished() const {
        if (state==Block) return guard<=0;
        if (state==Gaia) return age>=GaiaLength;
        if (state==Shield) return age>=FieldEnd;
        if (state==Hurt) return age>=HurtLength;
        if (freeMove()) return false;
        float length=0;
        for (float t:clips[state].times) length+=t;
        return age>=length;
    }

public:
    bool useParryCamera() const override { return false; }
    bool showControlHints() const override { return state!=Gaia; }

    float onHurt(Vector2 contact) override {
        hitSide=contact.x>=lastX?1:-1;
        raising=false;
        enter(Hurt);
        return 0;
    }

    int incomingDamage(int amount) const override {
        return resistance>0?(amount+1)/2:amount;
    }

    GuardResult intercept(Player& p,const IncomingAttack& attack,const Enemy& source) override {
        // Same contact test and paid parry window as main.cpp. Standard lets hurt()
        // consume that window and apply perfect block exactly once, including slow motion.
        if (!attack.projectile || p.parryTime<=0 || p.blocking || p.perfectTime>0 ||
            p.hp<=0 || p.dodging() || !CheckCollisionCircles(attack.to,2,p.position,10))
            return GuardResult::Standard;
        float dx=source.x-attack.to.x, dy=terrain().enemyY(attack.source)+5-attack.to.y;
        float speed=std::hypot(attack.velocity.x,attack.velocity.y);
        float factor=speed/std::max(1.f,std::hypot(dx,dy));
        pending={attack.to,{dx*factor,dy*factor},attack.damage};
        waitingForRelease=IsMouseButtonDown(MOUSE_BUTTON_RIGHT);
        if (!waitingForRelease) returns.push_back(pending);
        return GuardResult::Standard;
    }

    void update(Player& p,std::vector<Enemy>& enemies,float dt) override {
        bool moving=IsKeyDown(KEY_A)!=IsKeyDown(KEY_D);
        lastX=terrain().previousX(lastX);
        if (p.blocking) p.parryTime=0; // A held guard pays normal block cost, even during the window overlap.
        resistance=std::max(0.f,resistance-dt);
        chooseAction(p,moving);
        float previous=age;
        if (blendTime>0) blendTime=std::max(0.f,blendTime-dt);
        else age+=dt;

        if (state==Block) {
            guard=unit(guard+(p.blocking || raising?dt:-dt)/.20f);
            // Match the ordinary walk cycle by distance. Holding block halves
            // movement speed, and pressing against a wall must not cycle the feet.
            if (dt>0) {
                float distance=havePosition?std::abs(p.position.x-lastX):0;
                if (moving && terrain().onGround(p) && distance>0)
                    guardWalkTime=std::fmod(std::max(0.f,guardWalkTime)+distance/WalkSpeed,WalkCycle);
                else guardWalkTime=-1;
            }
        }
        if (state==Dash) {
            p.position.x=terrain().reach(p.position,startX+facing*DashDistance*smooth(age/.34f));
            p.dashTime=.05f;
            p.facing=facing;
        } else if (state==Gaia || state==Revive) {
            // Shared movement runs first. Do not charge Shift during a locked animation.
            if (p.dodging()) {
                p.stamina=std::min(100.f,p.stamina+22);
                p.dashTime=0;
                p.dash=Cooldown{};
            }
            if (p.parryTime>0) p.stamina=std::min(100.f,p.stamina+12);
            p.blocking=false;
            p.parryTime=p.guardTime=0;
            p.facing=facing;
            if (state==Gaia) gaiaMotion(p,enemies,previous);
            else {
                p.position={lastX,terrain().previousY(Ground)};
                p.verticalSpeed=0;
                p.invulnerable=std::max(p.invulnerable,.04f);
            }
        } else if (state==Attack || state==Crush || state==Taunt || state==Shield) {
            if (havePosition && previous>0) p.position.x=lastX;
            if (p.verticalSpeed<0) terrain().cancelJump(p); // No jumping out of an attack
            p.facing=facing;
        }
        if (state==Crush && previous<CrushLaunch && age>=CrushLaunch) {
            wave={p.position.x,0,facing,{},p.position.y,0};
            wave.room=std::abs(terrain().reach(p.position,p.position.x+facing*700)-p.position.x);
            pushWave(enemies,age-CrushLaunch);
        } else pushWave(enemies,dt);
        advanceReturns(p,enemies,dt);
        resolve(p,enemies,previous);
        advanceTaunt(p,enemies,dt);
        if (finished()) {
            if (state==Dash) p.dashTime=0;
            if (state==Attack && queued) enter(Attack);
            else if (state==Block && guardWalkTime>=0) {
                enter(Walk);
                age=guardWalkTime;
            } else { enter(Idle); locomotion(p,moving); }
        }
        lastX=p.position.x;
        havePosition=true;
    }
    void updateDead(Player&,float dt) override {
        if (state!=Death) { enter(Death); resistance=0; wave.age=-1; returns.clear(); }
        age=std::min(1.f,age+dt);
    }
    void onRevive() override { enter(Revive); }

private:
    float shieldHold() const {
        return 1-smooth((age-FieldClose)/(FieldEnd-FieldClose));
    }

    void drawField(float x,float y) const {
        float q=smooth((age-ShieldPlant)/(FieldOpen-ShieldPlant))*shieldHold();
        float growth=.30f+.70f*q;
        float scale=PreviewScale*growth;
        effect(art.shield,x,y-120*scale,640*scale,330*scale,q*(.86f+.14f*std::sin(age*7)));
        for (int i=0;i<22;i++) {
            float angle=std::fmod(age*.37f+i/22.f,1.f)*PI;
            float light=.45f+.55f*std::fabs(std::sin(age*4+i));
            Vector2 at{x+FieldRadius*growth*std::cos(angle),y-FieldHeight*growth*std::sin(angle)};
            DrawRectangleV(at,{1,1},Fade({255,219,112,255},q*light));
        }
    }

    void drawHurt(float x,float y,int dir) const {
        if (!art.raised.torso.id) { art.body(Idle,0,x,y,dir); return; }
        // Quick recoil, delayed shield inertia, then a small settling motion.
        float kick=smooth(age/.05f)*(1-smooth((age-.05f)/.15f));
        float settle=std::sin(PI*unit((age-.16f)/.12f));
        float lag=smooth(age/.095f)*(1-smooth((age-.095f)/.185f));
        float lean=hitSide*(-10*kick+2*settle);
        float recoil=hitSide*(2*kick+2*lag);
        Vector2 wrist{x+dir*25-recoil,y-19-5*lag};
        upperArm(art.casting.armor,{x+dir*12-recoil,y-26},
                 {x+dir*18-recoil,y-17-3*lag},wrist,dir);
        art.raised.body(x,y,dir,lean);
        art.raised.joint(wrist,{222.5f,176.5f},-18*lag+4*settle,dir);
    }

    void braceShield(float x,float y,int dir) const {
        const CastingRig& rig=art.bracing;
        if (!rig.torso.id || !rig.gear.id || !art.raised.gear.id || !art.casting.armor.id) { art.body(Block,12,x,y,dir); return; }
        float wind=smooth(age/.115f);
        float plant=smooth((age-.115f)/(ShieldPlant-.115f));
        float hold=shieldHold();
        float step=plant*hold;
        float lift=wind-plant;
        float impact=std::sin(PI*unit((age-ShieldPlant)/.16f));
        float breath=std::sin((age-FieldOpen)*5)*step;

        float shift=2*step-2*lift;
        // Shift onto the rear boot, then bring the leading boot down.
        auto boot=[&](float start,float width,float dx,float dy) {
            float edge=dir>0?start-100:100-start-width;
            DrawTexturePro(rig.torso,{start,120,dir*width,36},
                           {x+edge*Scale+dir*dx,y-30*Scale+dy,width*Scale,36*Scale},
                           {0,0},0,WHITE);
        };
        boot(33,58,0,0);
        boot(112,88,3*step,-5*lift);
        float dip=step+2*impact+.5f*breath;
        // Keep the bent elbow tucked against the chest under the moving cuff.
        DrawTexturePro(art.casting.armor,{0,0,dir*42.f,36},
                       {x+dir*(shift-15),y-19+dip,19,16},{9.5f,8},-15.f*dir,{190,160,146,255});
        DrawTexturePro(rig.torso,{0,0,dir*200.f,130},
                       {x+dir*shift,y-10+dip,200*Scale,130*Scale},
                       {100*Scale,125*Scale},dir*(1.5f*step-3*lift),WHITE);

        // Brace the shield across the body as it expands,
        // keeping the point planted and the helmet behind the upper rim.
        float grow=smooth((age-.11f)/(FieldOpen-.11f))*hold;
        Vector2 center{x+dir*(25+shift-19*grow),y-19-2*lift-12.5f*grow};
        float tilt=10*grow, size=1+1.3f*grow;
        art.raised.joint(center,{222.5f,176.5f},tilt,dir,WHITE,size);

        // Rotate the free claw over the near rim as it comes within reach.
        // Follow the contact point in shield space so the fingers stay planted.
        float reach=smooth((age-.055f)/.195f)*hold;
        float c=std::cos(tilt*DEG2RAD), s=std::sin(tilt*DEG2RAD);
        Vector2 rim{center.x+dir*Scale*size*(-17*c-7*s),center.y+Scale*size*(-17*s+7*c)};
        Vector2 palm{mix(x+dir*(shift-16),rim.x-dir*2,reach*grow),
                     mix(y-20+dip,rim.y,reach)};
        rig.joint(palm,{120,174},-83*reach,dir);

        float t=(age-ShieldPlant)/.24f;
        if (t<0 || t>=1) return;
        // A short spray of dust marks the planted foot without shaking the camera.
        for (int i=0;i<10;++i) {
            float radius=(4+3*(i%5))*(1-(1-t)*(1-t));
            float height=(2+i%3)*4*t*(1-t);
            float px=x+dir*(23+(i%2?1:-1)*radius);
            DrawRectangleV({px,y-height},{3-2*t,1},Fade({255,211,135,255},1-t));
        }
    }

    void summon(float x,float y) const {
        // The far arm opens first, both hands rise, then drive forward with the orb.
        float recover=1-smooth((age-2.46f)/.32f);
        float up=smooth((age-.51f)/.59f)*recover;
        float cast=smooth((age-GaiaRelease+.08f)/.34f)*recover;
        float recoil=smooth((age-2.36f)/.24f);
        float pulse=std::sin((age-1.05f)*8)*up*(1-cast);
        auto point=[&](float dx,float dy) {return Vector2{x+facing*dx,y+dy};};
        float reach=cast*(1-.32f*recoil);
        Vector2 far=point(21+1*up+12*reach,-25-26*up+24*cast+1.2f*pulse);
        Vector2 near=point(-14+5*up+27*reach,-28-23*up+28*cast-1.2f*pulse);
        upperArm(art.casting.armor,point(11,-32),point(21+7*up,-23-13*up+5*cast),far,facing);
        art.casting.joint(far,{126,152},-75-68*up+64*cast,facing,{205,174,152,255});
        art.casting.body(x,y,facing);
        // Shoulder under the moving bracer, covering the socket exposed by its swing.
        Vector2 shoulder=point(-10,-29);
        DrawTexturePro(art.casting.armor,{0,0,facing*42.f,36},
                       {shoulder.x,shoulder.y+2,19,16},{9.5f,8},0,WHITE);
        upperArm(art.casting.armor,shoulder,point(-17-2*up+18*reach,-26-10*up+16*cast),near,facing);
        art.casting.joint(near,{126,152},-140*up+77*cast+3*pulse,facing);
        if (age<.85f || age>2.34f) return;
        float light=smooth((age-.85f)/.24f)*(1-smooth((age-2.06f)/.28f));
        for (Vector2 hand:{near,far}) {
            Vector2 palm{hand.x+facing*(2+8*cast),hand.y-10+6*cast};
            DrawCircleV(palm,6,Fade(ORANGE,.24f*light));
            DrawCircleV(palm,2,Fade(GOLD,.88f*light));
            for (int i=0;i<6;i++) {
                float t=std::fmod(age*1.9f+i/6.f,1.f);
                float arc=std::sin(t*PI);
                Vector2 pos{mix(palm.x,x+facing*6,t)+arc*5*std::sin(i*3.7f),palm.y-arc*6-t*16};
                DrawCircleV(pos,1,Fade({255,238,159,255},arc*light));
            }
        }
    }

    void drawDescent(float x,float y,int dir,float landing) const {
        // Continue directly from the apex (12), unfold the legs (16), then
        // plant both feet (20). Height also handles fast drops with S held.
        float extend=terrain().caughtOnEdge()?1:unit(1-(terrain().floorBelow({x,y-Foot})-y)/46.f);
        int frame=12+int(4*extend+.5f);
        if (landing>0) frame=16+int(4*unit(landing/.12f)+.5f);
        // The two transitional cells have different foot offsets.
        float offset=frame==17?-5:frame==18?4:0;
        art.body(Jump,frame,x,y+offset*Scale,dir);
    }

    void drawGaia(float x,float y) const {
        if (age<.15f || age>=3.8f) art.body(Idle,0,x,y,facing);
        else if (age<.51f) art.body(Jump,int(12*unit((age-.15f)/.36f)),x,y,facing);
        else if (age<2.78f && art.casting.torso.id) summon(x,y);
        else drawDescent(x,y,facing,age-3.65f);
        if (age<GaiaImpact) {
            float r=11+2*std::sin(age*9);
            float cy=aimY-25;
            for (int side:{-1,1}) {
                Vector2 tip{aimX+side*r,cy};
                DrawLineEx(tip,{tip.x+side*4,cy-4},1.5f,GOLD);
                DrawLineEx(tip,{tip.x+side*4,cy+4},1.5f,GOLD);
            }
        }
        // Anchor the original 96 screen-space cels to the leap, palms and target.
        // The atlas itself contains downward travel in cells 51-61. Subtract it
        // before moving the orb in world space so it never overshoots a moving target.
        int n=std::min(95,int(age*24));
        float width=400, cx=startX, cy=startY+Foot;
        float anchorX=200, anchorY=242;
        if (n>=62) {
            cx=aimX;
            cy=aimY+Foot;
            width=mix(480,640,smooth((age-GaiaImpact)/.24f));
        } else if (n>=20) {
            constexpr float descent[]={70,73,83,96,113,131,150,168,182,192,198};
            float flight=unit((age-GaiaRelease)/(GaiaImpact-GaiaRelease));
            float growth=smooth((age-.94f)/1.18f);
            anchorX=n<=51?mix(182,198,smooth((n-25)/20.f)):198+11*smooth(flight);
            anchorY=n<51?76+5*std::sin((n-23)*.16f):descent[n-51];
            float aboveHands=y-78-42*growth;
            cx=mix(x+facing*6,aimX,smooth(flight));
            cy=mix(aboveHands,aimY-21,flight*flight);
            width=mix(330,385,growth);
        }
        float scale=width/400;
        float left=cx-scale*(facing>0?anchorX:400-anchorX);
        float top=cy-anchorY*scale;
        Rectangle src{float(n%8*400),float(n%32/8*300),400.f*facing,300};
        Texture2D atlas=art.gaia[n/32];
        if (!atlas.id) return;
        if (art.flashes[n].a) DrawRectangleRec(terrain().view(),art.flashes[n]);
        // The fading take-off ring shares a few cels with the first spark.
        // Keep its bottom half planted at the original jump point.
        bool split=n>=20 && n<=26;
        if (split) src.height=150;
        float height=src.height*scale;
        DrawTexturePro(atlas,src,{left,top,width,height},{0,0},0,WHITE);
        if (split) {
            src.y+=150;
            DrawTexturePro(atlas,src,{startX-200,startY+Foot-92,400,150},{0,0},0,WHITE);
        }
    }

    void drawEffects(float x,float y,int dir) const {
        if (state==Attack) {
            float q=unit((age-.30f)/.26f);
            effect(art.claw,x+dir*(85+45*q)*Scale,y-62*Scale,(100+60*q)*Scale,
                   (72+43*q)*Scale,std::sin(PI*q),dir);
        }
        if (state==Taunt) {
            float q=tauntProgress(age), pulse=std::sin(PI*q);
            effect(art.shock,x,y-25*PreviewScale,(80+700*smooth(q))*PreviewScale,
                   (40+115*q)*PreviewScale,.85f*pulse,dir);
            effect(art.mark,x,y-170*Scale,95*PreviewScale,83*PreviewScale,.9f*pulse,dir);
        }
        if (state==Revive) {
            float q=std::sin(PI*unit(age/.88f));
            effect(art.shock,x,y-10*PreviewScale,(180+40*q)*PreviewScale,
                   (54+18*q)*PreviewScale,.55f*q,dir);
            for (int i=0;i<22;i++) {
                float t=std::fmod(age*1.4f+i*.17f,1.f);
                Vector2 at{x+std::sin(i*2.4f)*(86-24*t)*Scale,y-t*125*Scale};
                DrawRectangleV(at,{1,1},Fade({255,220,92,255},.82f*q*(1-t)));
            }
        }
    }

public:
    void drawScreenEffects() const override {
        if (resistance<=0) return;
        DrawRectangle(8,58,72,18,{36,52,68,255});
        DrawText("DMG -50%",16,60,10,GOLD);
        DrawRectangle(16,72,int(55*resistance/ResistanceDuration),2,GOLD);
    }

    void draw(const Player& p) const override {
        float x=p.position.x, y=p.position.y+Foot;
        for (const ReturnShot& shot:returns) {
            Vector2 tail{shot.pos.x-shot.velocity.x*.07f,shot.pos.y-shot.velocity.y*.07f};
            DrawLineEx(tail,shot.pos,1,{90,68,68,255});
            DrawCircleV(shot.pos,2,{249,237,191,255});
        }
        if (wave.age>=0) {
            float q=wave.progress(), size=crushSize(q), alpha=unit((1-q)*5);
            float px=wave.origin+wave.dir*wave.offset();
            effect(art.projectile,px,wave.y+Foot-size*.47f,size*1.18f,size,alpha,wave.dir);
            effect(art.wave,px-wave.dir*55*PreviewScale,wave.y+Foot-35*PreviewScale,
                   175*PreviewScale,90*PreviewScale,.55f*alpha,wave.dir);
        }
        if (state==Gaia) { drawGaia(x,y); return; }
        if (state==Hurt) { drawHurt(x,y,p.facing); return; }
        if (state==Shield) { drawField(x,y); braceShield(x,y,p.facing); return; }
        if (state==Block && guardWalkTime>=0) {
            int frame=std::min(23,int(guardWalkTime*24/WalkCycle));
            if (!art.guardStride.id) { art.body(Walk,frame,x,y,p.facing); return; }
            float bob=1-std::cos(guardWalkTime*4*PI/WalkCycle);
            float lift=smooth(guard);
            Vector2 wrist{x+p.facing*(23-2*lift),y-19-5*lift-bob};
            Vector2 elbow{x+p.facing*15,y-19-bob};
            upperArm(art.casting.armor,{x+p.facing*10,y-25-bob},elbow,wrist,p.facing);
            Art::frame(art.guardStride,frame,x,y,p.facing);
            art.raised.joint(wrist,{222.5f,176.5f},5*lift,p.facing);
        } else if (blendTime>0) {
            int sub=std::min(3,int((.10f-blendTime)*40));
            art.body(transition,stride*4+sub,x,y,p.facing);
        } else if (state==Fall || state==Land) {
            drawDescent(x,y,p.facing,state==Land?age:0);
        } else art.body(state,cell(),x,y,p.facing);
        drawEffects(x,y,p.facing);
    }
};

RegisterCharacter<WarGreymon> registration("wargreymon");
}
