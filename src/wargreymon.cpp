#include "character.h"
#include <cmath>
#include <string>

// WarGreymon V13. The arena owns input buffering, jumping, stamina and damage feedback.
// Atlases retain their original (160,224) foot anchor and right-facing artwork.
namespace {
constexpr float Ground = 242, Foot = 22, Left = 17, Right = 623;
constexpr float Scale = .4f, PreviewScale = Scale / 1.25f;
constexpr float DashLength = .38f, DashDistance = 170*PreviewScale;
constexpr float FieldOpen = .27f, FieldClose = 2.47f, FieldEnd = 2.8f;
constexpr float FieldRadius = 300*PreviewScale, FieldHeight = 268*PreviewScale;
constexpr float GaiaImpact = 2.55f, GaiaLength = 4;
constexpr int ClawDamage = 30, CrushDamage = 45, GaiaDamage = 120;
constexpr float FieldCD = 10, CrushCD = 6, TauntCD = 8, GaiaCD = 35;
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
// Land uses the last two fall poses. Shield and Gaia use separate effect timelines.
constexpr Clip clips[] = {
    {"idle", {}},
    {"walk", {.10f,.10f,.10f,.10f,.10f,.10f}},
    {"jump", {.07f,.07f,.08f,.08f,.08f,.08f}},
    {"fall", {.07f,.07f,.07f,.07f,.07f,.07f}},
    {"dash", {.05f,.05f,.065f,.065f,.07f,.08f}},
    {"attack", {.09f,.12f,.09f,.10f,.13f,.12f}},
    {"block", {}},
    {"parry", {.05f,.055f,.05f,.07f,.075f,.09f}},
    {nullptr, {}},
    {"skill2_shield_crush", {.09f,.13f,.14f,.17f,.23f,.49f}},
    {"skill3_taunt", {.10f,.12f,.13f,.30f,.21f,.18f}},
    {nullptr, {}},
    {"hit", {.05f,.07f,.07f,.08f,.08f,.10f}},
    {"death", {.10f,.12f,.14f,.16f,.16f,.20f}},
    {"revive", {.18f,.16f,.16f,.14f,.12f,.12f}},
    {nullptr, {}},
    {"idle_to_walk", {}}, {"walk_to_idle", {}}
};
static_assert(sizeof(clips)/sizeof(Clip)==ActionCount,"Missing WarGreymon animation");

struct Art {
    Texture2D poses[ActionCount]{}, gaia[3]{};
    Texture2D claw{}, spark{}, shield{}, projectile{}, wave{}, mark{}, shock{};

    static Texture2D load(const std::string& name, int filter=TEXTURE_FILTER_POINT) {
        std::string path=std::string(GetApplicationDirectory())+"resources/wargreymon/"+name+".png";
        Texture2D t=LoadTexture(path.c_str());
        if (t.id) SetTextureFilter(t,filter);
        return t;
    }
    Art() {
        for (int i=0;i<ActionCount;i++)
            if (clips[i].name) poses[i]=load(std::string("animations/")+clips[i].name);
        for (int i=0;i<3;i++) gaia[i]=load("vfx/gaia_0"+std::to_string(i));
        claw=load("vfx/claw_slash_static");
        spark=load("vfx/hit_spark_static");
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
        for (auto t:{claw,spark,shield,projectile,wave,mark,shock}) if (t.id) UnloadTexture(t);
    }
    void body(Action pose,int cell,float x,float y,int dir) const {
        Rectangle src{float(cell%6*384),float(cell/6*256),dir*384.f,256};
        Rectangle dst{x-(dir>0?160:224)*Scale,y-224*Scale,384*Scale,256*Scale};
        DrawTexturePro(poses[pose],src,dst,{0,0},0,WHITE);
    }
};

void effect(Texture2D tex,float x,float y,float w,float h,float alpha,int dir=1) {
    if (alpha<=0) return;
    DrawTexturePro(tex,{0,0,float(dir*tex.width),float(tex.height)},
                   {x-w/2,y-h/2,w,h},{0,0},0,Fade(WHITE,unit(alpha)));
}

void guardArc(float x,float y,int dir,float amount,float age) {
    auto point=[&](float a) {
        return Vector2{x+dir*(47+56*std::cos(a))*Scale,y+(-60+54*std::sin(a))*Scale};
    };
    for (int pass=0;pass<2;pass++) {
        Color tint=pass?Color{255,226,123,255}:Color{255,143,28,255};
        for (int i=0;i<28;i++)
            DrawLineEx(point(-1.15f+2.3f*i/28),point(-1.15f+2.3f*(i+1)/28),
                       (pass?2:7)*Scale,Fade(tint,(pass?.92f:.31f)*amount));
    }
    for (int i=0;i<4;i++)
        DrawRectangleV(point(-1.15f+2.3f*std::fmod(age*.6f+i*.25f,1.f)),
                       {1,1},Fade({255,239,164,255},amount));
}

float crushProgress(float t) { return unit((t-.36f)/.88f); }
float crushOffset(float q) { return (80+760*q)*PreviewScale; }
float crushSize(float q) { return mix(125,260,smooth(q/.24f))*PreviewScale; }
float tauntProgress(float t) { return unit((t-.25f)/.77f); }

class WarGreymon final : public Character {
    Art art;
    Action state=Idle, transition=Idle;
    int facing=1, seenHurts=-1, stride=0;
    float age=0, blendTime=0, guard=0, previousPerfect=0;
    float startX=0, lastX=Player{}.position.x;
    bool havePosition=false, queued=false;
    std::vector<bool> struck;
    // Taunted opponents approach the tank even after the shout animation ends.
    struct Target { size_t index; float remaining; };
    std::vector<Target> targets;

    void enter(Action next) {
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
        if (p.position.y<Ground) next=p.verticalSpeed<0?Jump:Fall;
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
            if (std::abs(dx)>26 && e.windup<=0)
                e.x+=(dx>0?1:-1)*std::min(std::abs(dx)-26,speed*dt*e.effect.speed);
        }
        targets.erase(std::remove_if(targets.begin(),targets.end(),
            [](const Target& entry){return entry.remaining<=0;}),targets.end());
    }

    void resolve(Player& p,std::vector<Enemy>& enemies,float previous) {
        if (state==Shield && age>=FieldOpen && age<FieldClose) protect(p);
        if (state==Gaia && previous<GaiaImpact && age>=GaiaImpact) {
            for (Enemy& e:enemies) if (e.hp>0 && e.platform==0) damage(e,GaiaDamage);
            return;
        }
        if (state!=Attack && state!=Crush && state!=Taunt) return;
        struck.resize(enemies.size(),false);
        for (size_t i=0;i<enemies.size();i++) {
            Enemy& e=enemies[i];
            if (struck[i] || e.hp<=0 || e.platform!=0) continue;
            float ahead=(e.x-p.position.x)*facing;
            if (state==Attack) {
                if (age<.30f || previous>=.56f || ahead<-8 || ahead>60) continue;
                damage(e,ClawDamage);
            } else if (state==Crush) {
                if (age<.36f || previous>=1.24f) continue;
                float q=crushProgress(age);
                float halfWidth=.45f*crushSize(q)+9;
                float from=previous<.36f?0:crushOffset(crushProgress(previous));
                if (ahead<std::max(-8.f,from-halfWidth) || ahead>crushOffset(q)+halfWidth) continue;
                damage(e,CrushDamage);
            } else {
                float radius=mix(40*PreviewScale,TauntRadius,smooth(tauntProgress(age)));
                if (age<.25f || std::abs(ahead)>radius || e.boss) continue;
                e.windup=0;
                e.cooldown=std::max(e.cooldown,.65f);
                targets.push_back({i,TauntDuration});
            }
            struck[i]=true;
        }
    }

    void gaiaMotion(Player& p) const {
        float airX=320-facing*108.f;
        float rise=smooth((age-.45f)/.6f), land=smooth((age-2.58f)/1.07f);
        float lift=rise*(1-land);
        p.position.x=age<.45f?mix(startX,320,smooth(age/.45f)):mix(320,airX,lift);
        float bob=age>=1.05f && age<2.58f?4*std::sin((age-1.05f)*7):0;
        p.position.y=Ground-(230*lift+bob)*.6f;
        p.verticalSpeed=0;
        p.invulnerable=std::max(p.invulnerable,.04f);
    }

    void chooseAction(Player& p,bool moving) {
        bool perfect=p.perfectTime>previousPerfect;
        previousPerfect=p.perfectTime;
        bool hit=seenHurts>=0 && p.hurtHits!=seenHurts;
        seenHurts=p.hurtHits;
        if (hit) enter(Hurt);
        if (state==Gaia || state==Revive || state==Dash) return;
        if (p.dodging()) {
            facing=p.facing;
            startX=havePosition?lastX:p.position.x;
            enter(Dash);
            p.dash.start(DashLength);
            return;
        }
        if (perfect || (p.parryTime>0 && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))) {
            enter(Parry);
            return;
        }
        if (p.blocking && p.perfectTime<=0) {
            if (state!=Block) enter(Block);
            return;
        }
        if (state==Hurt && !p.staggered() && (moving || p.attackPressed)) enter(Idle);
        if (state==Attack && p.attackPressed) queued=true;
        if (!freeMove() || p.staggered()) return;
        locomotion(p,moving);
        if (p.position.y<Ground) return;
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
            p.skills[SkillR].start(TauntCD);
        } else if (IsKeyPressed(KEY_F) && p.skills[Ultimate].ready()) {
            enter(Gaia);
            startX=p.position.x;
            p.skills[Ultimate].start(GaiaCD);
        }
    }

    // Convert the authored six-key timeline to a cell in the interpolated atlas.
    int cell() const {
        if (state==Idle || state==Shield) return int(age*24)%48;
        if (state==Block) return int(smooth(guard)*12+.5f);
        const Clip& clip=clips[state==Land?Fall:state];
        float t=state==Walk?std::fmod(age,.6f):age;
        for (int k=state==Land?4:0;k<6;k++) {
            if ((state==Jump || state==Fall) && k==3) return 12;
            if (t<clip.times[k]) {
                int index=k*4+std::min(3,int(4*t/clip.times[k]));
                return state>=Attack && state!=Land?std::min(index,20):index;
            }
            t-=clip.times[k];
        }
        return state==Land || state<=Dash?23:20;
    }
    bool finished() const {
        if (state==Block) return guard<=0;
        if (state==Gaia) return age>=GaiaLength;
        if (state==Shield) return age>=FieldEnd;
        if (freeMove()) return false;
        float length=0;
        for (float t:clips[state].times) length+=t;
        return age>=length;
    }

public:
    void update(Player& p,std::vector<Enemy>& enemies,float dt) override {
        bool moving=IsKeyDown(KEY_A)!=IsKeyDown(KEY_D);
        chooseAction(p,moving);
        float previous=age;
        if (blendTime>0) blendTime=std::max(0.f,blendTime-dt);
        else age+=dt;

        if (state==Block) guard=unit(guard+(p.blocking?dt:-dt)/.20f);
        if (state==Dash) {
            p.position.x=std::max(Left,std::min(Right,startX+facing*DashDistance*smooth(age/.34f)));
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
            if (state==Gaia) gaiaMotion(p);
            else {
                p.position={lastX,Ground};
                p.verticalSpeed=0;
                p.invulnerable=std::max(p.invulnerable,.04f);
            }
        } else if (state==Attack || state==Crush || state==Taunt || state==Shield) {
            if (havePosition && previous>0) p.position.x=lastX;
            p.position.y=Ground;
            p.verticalSpeed=0;
            p.facing=facing;
        }
        resolve(p,enemies,previous);
        advanceTaunt(p,enemies,dt);
        if (finished()) {
            if (state==Dash) p.dashTime=0;
            if (state==Attack && queued) enter(Attack);
            else { enter(Idle); locomotion(p,moving); }
        }
        lastX=p.position.x;
        havePosition=true;
    }
    void updateDead(Player&,float dt) override {
        if (state!=Death) enter(Death);
        age=std::min(1.f,age+dt);
    }
    void onRevive() override { enter(Revive); }

private:
    void drawField(float x,float y) const {
        float q=smooth(age/FieldOpen)*(1-smooth((age-FieldClose)/(FieldEnd-FieldClose)));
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

    void drawGaia(float x,float y) const {
        Action pose=Idle;
        int key=0;
        if (age<.45f) pose=age>.15f?Jump:Idle;
        else if (age<1.05f) { pose=Jump; key=std::min(3,1+int((age-.45f)/.2f)); }
        else if (age<2.58f) { pose=Jump; key=3; }
        else if (age<3.65f) { pose=Fall; key=age<3.4f?2:4; }
        art.body(pose,key*4,x,y,facing);
        // Keep the original 4:3 orb round. Expand the blast across the wider arena at impact.
        int n=std::min(95,int(age*24));
        float offset=(startX-320)*(1-smooth(age/.45f));
        float width=mix(480,640,smooth((age-2.40f)/.20f));
        Rectangle src{float(n%8*400),float(n%32/8*300),400.f*facing,300};
        Rectangle dst{320-width/2+offset,Ground+Foot-485*.6f,width,360};
        // Each cel has its own translucent backdrop. Continue the corner tint into
        // the margins so the edge of the 4:3 frame is invisible on a 16:9 stage.
        Texture2D atlas=art.gaia[n/32];
        auto margin=[&](float x,float y,float w,float h) {
            if (w>0 && h>0)
                DrawTexturePro(atlas,{src.x,src.y,1,1},{x,y,w,h},{0,0},0,WHITE);
        };
        float bottom=dst.y+dst.height;
        margin(0,0,dst.x,bottom);
        margin(dst.x+width,0,640-dst.x-width,bottom);
        margin(0,bottom,640,360-bottom);
        DrawTexturePro(atlas,src,dst,{0,0},0,WHITE);
    }

    void drawEffects(float x,float y,int dir) const {
        if (state==Block) guardArc(x,y,dir,smooth(guard),age);
        if (state==Parry) {
            guardArc(x,y,dir,std::sin(PI*unit(age/.39f)),age);
            float q=unit((age-.10f)/.2f);
            effect(art.spark,x+dir*83*Scale,y-57*Scale,64*Scale,64*Scale,.85f*std::sin(PI*q),dir);
        }
        if (state==Attack) {
            float q=unit((age-.30f)/.26f);
            effect(art.claw,x+dir*(85+45*q)*Scale,y-62*Scale,(100+60*q)*Scale,
                   (72+43*q)*Scale,std::sin(PI*q),dir);
        }
        if (state==Crush && age>=.36f) {
            float q=crushProgress(age), size=crushSize(q), alpha=unit((1-q)*5);
            float px=x+dir*crushOffset(q);
            effect(art.projectile,px,y-size*.47f,size*1.18f,size,alpha,dir);
            effect(art.wave,px-dir*55*PreviewScale,y-35*PreviewScale,
                   175*PreviewScale,90*PreviewScale,.55f*alpha,dir);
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
    void draw(const Player& p) const override {
        float x=p.position.x, y=p.position.y+Foot;
        if (state==Gaia) { drawGaia(x,y); return; }
        if (state==Shield) drawField(x,y);
        if (blendTime>0) {
            int sub=std::min(3,int((.10f-blendTime)*40));
            art.body(transition,stride*4+sub,x,y,p.facing);
        } else {
            Action pose=state==Land?Fall:state==Shield?Idle:state;
            art.body(pose,cell(),x,y,p.facing);
        }
        drawEffects(x,y,p.facing);
    }
};

RegisterCharacter<WarGreymon> registration("wargreymon");
}
