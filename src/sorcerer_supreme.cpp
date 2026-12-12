#include "character.h"
#include <array>
#include <cmath>
#include <limits>
#include <string>

namespace {
constexpr float Scale = 0.375f, FootRow = 192, GroundOffset = 22;
constexpr float DeckY = 264, WorldWidth = 640, SkullHeight = 32, SkullHalfWidth = 9;
// Keep the caster below the controls panel and low enough to aim at skeletons on the pier.
constexpr float FlightTop = 140, FlightBottom = DeckY - GroundOffset - 8;
constexpr float FlightSpeed = 110, SideMargin = 17;
constexpr float ComboWindow = 0.65f, MissileSpeed = 300, MissileRange = 196, BeamRange = 326;

struct Cast {
    int frames, releaseFrame, damage;
    float frameTime, recovery;
};
constexpr Cast Casts[] = {{6, 2, 15, .045f, .070f}, {6, 2, 17, .045f, .075f},
                          {8, 3, 32, .046f, .125f}};

struct Sheet {
    Texture2D texture{};
    int frames, rows;
    Sheet(const char* name, int count, int rowCount=1) : frames(count), rows(rowCount) {
        std::string path = std::string(GetApplicationDirectory()) + "resources/sorcerer_supreme/" + name + ".png";
        texture = LoadTexture(path.c_str());
        if (texture.id) SetTextureFilter(texture, TEXTURE_FILTER_POINT);
    }
    Sheet(const Sheet&) = delete;
    Sheet& operator=(const Sheet&) = delete;
    ~Sheet() { if (texture.id) UnloadTexture(texture); }
    void draw(int frame, int facing, Rectangle dest, int row=0) const {
        float width = float(texture.width / frames);
        float height = float(texture.height / rows);
        DrawTexturePro(texture, {frame*width, row*height, facing*width, height}, dest, {0,0}, 0, WHITE);
    }
};

struct Missile {
    Vector2 tip;
    int dir, damage;
    float remaining, age = 0, trailTime = 0;
    float sweepFrom;  // Include the space between the caster and palm on release.
};
struct Beam {
    float time = 0;
    std::vector<bool> struck;
};
struct Ember {
    Vector2 pos, velocity;
    float age, life;
};

constexpr float OpenTime=.32f, EnterTime=.14f, TransitTime=.035f, ExitTime=.16f;
constexpr float BlinkTime=OpenTime+EnterTime+TransitTime+ExitTime, CloseTime=.23f;
constexpr float BlinkDistance=120.f, DashHold=.06f;
float fraction(float value) { return std::max(0.f,std::min(1.f,value)); }
float ease(float value) { float t=fraction(value); return t*t*(3-2*t); }
struct Blink {
    float time=-1, start=0, end=0, y=0, entry=0, exit=0;
    int dir=1;
    bool airborne=false;
    bool active() const { return time>=0; }
};

float distanceToEdge(float x, int dir) { return std::max(0.f, dir > 0 ? WorldWidth-x : x); }
bool touches(const Enemy& e, float start, float end, float y, float radius) {
    return e.hp > 0 && y+radius >= DeckY-SkullHeight && y-radius <= DeckY
        && e.x+SkullHalfWidth >= std::min(start,end) && e.x-SkullHalfWidth <= std::max(start,end);
}
void damage(Enemy& e, int amount) { e.hp = std::max(0, e.hp-amount); }

enum class Defense { Idle, Raising, Predict, Barrier, Recover, Return };
constexpr float HealRadius=160, HealRelease=.42f, HealDuration=.72f, HealCooldown=8;
constexpr int HealAmount=35;
constexpr Color HealGreen{102,255,0,255}, HealHighlight{215,255,166,255}; // #66FF00 and its highlight
struct Restoration {
    Vector2 position;
    int amount;
};

Vector2 radial(Vector2 center,float r,float angle) {
    return {center.x+r*std::cos(angle),center.y+r*std::sin(angle)};
}
void healingCross(Vector2 pos,float r,float opacity) {
    Color light=Fade(HealHighlight,opacity);
    DrawCircleV(pos,r*1.45f,Fade(HealGreen,opacity*.65f));
    DrawLineEx({pos.x-r,pos.y},{pos.x+r,pos.y},r*.64f,light);
    DrawLineEx({pos.x,pos.y-r},{pos.x,pos.y+r},r*.64f,light);
}

// Two counter-rotating rings with petal-shaped chords and luminous hour marks.
void healingSeal(Vector2 center,float radius,float angle,float opacity) {
    if (radius<2 || opacity<=0) return;
    Color light=Fade(HealHighlight,opacity), green=Fade(HealGreen,opacity*.85f);
    DrawCircleV(center,radius,Fade({37,128,0,255},opacity*.23f));
    if (radius>32) {
        for (int k=1;k<=4;k++)
            DrawRing(center,radius-4*k,radius+2*k,0,360,96,Fade(HealGreen,opacity*.08f));
        for (int i=0;i<12;i++) {
            float a=angle+i*PI/6;
            Vector2 inner=radial(center,radius*.48f,a), outer=radial(center,radius*.78f,a);
            for (int side:{-1,1}) {
                Vector2 corner=radial(center,radius*.62f,a+side*.105f);
                DrawLineEx(inner,corner,1,green);
                DrawLineEx(corner,outer,1,light);
            }
        }
    }
    DrawRing(center,radius-2,radius,0,360,96,Fade(HealGreen,opacity));
    DrawRing(center,radius*.88f-1,radius*.88f,0,360,96,green);
    for (int i=0;i<12;i++) {
        float a=angle+i*PI/6;
        DrawLineEx(radial(center,radius*.9f,a),radial(center,radius,a),2,light);
        DrawRing(center,radius*.94f-1,radius*.94f,a*RAD2DEG+6,a*RAD2DEG+24,8,green);
        Vector2 tip=radial(center,radius*.86f,a-2*angle);
        for (int side:{-1,1})
            DrawLineEx(tip,radial(center,radius*.42f,a-2*angle+side*PI/4),1,green);
        if (i%3==0) healingCross(tip,std::min(4.f,radius*.08f),opacity);
    }
}
constexpr float PredictWindow=.15f, LookAhead=.14f, MissRecovery=.17f;
constexpr float ReturnTime=.60f, ReturnImpact=.32f;
struct ReturnSpell {
    size_t source=0;
    int damage=0, facing=1;
    bool projectile=false, hit=false;
    Vector2 caster{}, incoming{}, entry{}, exit{}, target{};
};

Vector2 mixPoint(Vector2 a, Vector2 b, float t) {
    t=fraction(t);
    return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t};
}
Vector2 shieldCenter(const Player& p) { return {p.position.x+20*p.facing,p.position.y-3}; }
// Intersect the swept attack with the same projected disc used by the artwork.
bool shieldContact(const Player& p, Vector2 from, Vector2 to, Vector2& contact) {
    if ((from.x-p.position.x)*p.facing<0 || (to.x-from.x)*p.facing>=0) return false;
    Vector2 center=shieldCenter(p);
    float x=(from.x-center.x)/18, y=(from.y-center.y)/33;
    float dx=(to.x-from.x)/18, dy=(to.y-from.y)/33;
    float c=x*x+y*y-1, a=dx*dx+dy*dy, b=x*dx+y*dy;
    if (c<=0) { contact=from; return true; }
    float disc=b*b-a*c;
    if (a<=0 || disc<0) return false;
    float t=(-b-std::sqrt(disc))/a;
    if (t<0 || t>1) return false;
    contact=mixPoint(from,to,t);
    return true;
}

class SorcererSupreme final : public Character {
    Sheet idle{"sorcerer_supreme_idle",8}, air{"sorcerer_supreme_air",8}, walk{"sorcerer_supreme_walking",6};
    Sheet first{"sorcerer_supreme_attack1",6}, second{"sorcerer_supreme_attack2",6}, third{"sorcerer_supreme_attack3",8};
    Sheet hover{"sorcerer_supreme_hover",8}, glide{"sorcerer_supreme_flight",8};
    Sheet flightGuard{"sorcerer_supreme_flight_guard",12}, flightDash{"sorcerer_supreme_flight_dash",16};
    Sheet airFirst{"sorcerer_supreme_air_attack1",6}, airSecond{"sorcerer_supreme_air_attack2",6}, airThird{"sorcerer_supreme_air_attack3",8};
    Sheet boltArt{"golden_missile",8}, beamArt{"golden_beam",8}, sealArt{"casting_seal",8};
    Sheet dashArt{"sorcerer_supreme_dash",16}, airDashArt{"sorcerer_supreme_air_dash",16}, portalArt{"blink_portal",16};
    Sheet guardArt{"sorcerer_supreme_guard",12}, airGuardArt{"sorcerer_supreme_air_guard",12};
    Sheet guardWalkArt{"sorcerer_supreme_guard_walk",6,5};
    Sheet barrierArt{"golden_barrier",16};
    Sheet healArt{"sorcerer_supreme_heal",12,3};
    float healCast=-1, pulseAge=-1;
    Vector2 pulseCenter{};
    std::vector<Restoration> restorations;
    Defense defense=Defense::Idle;
    float defenseTime=0;
    ReturnSpell counter;
    Blink blink, closing;
    std::array<const Sheet*,3> casts{{&first,&second,&third}};
    std::array<const Sheet*,3> airCasts{{&airFirst,&airSecond,&airThird}};
    std::vector<Missile> missiles;
    std::vector<Ember> embers;
    Beam beam;
    int stage = -1, nextStage = 0, buffered = 0, castDir = 1;
    int seenHits = -1;  // Last Player::hurtHits; -1 = not read yet
    float castTime = 0, comboTime = 0, walkTime = 0, idleTime = 0;
    bool released = false, walking = false;
    bool flying = false, gliding = false;
    // Shared movement runs first. Keep only the last movement state, so damage,
    // parries and other changes to Player survive a cast.
    struct Motion {
        Vector2 position;
        float verticalSpeed;
        int facing;
        bool dodging;
    } lastMotion{};
    bool haveMotion = false;

    void setDefense(Defense state) {
        defense=state;
        defenseTime=0;
    }
    void updateDefense(Player& p,std::vector<Enemy>& enemies,float dt) {
        bool paidPress=IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) && p.parryTime>0;
        p.parryTime=0; // This hero resolves taps against incoming trajectories.
        if (defense==Defense::Return) {
            // perfectTime uses world time; hero dt is slowed by the shared perfect-block camera.
            defenseTime=ReturnTime-p.perfectTime;
            if (p.dodging()) { p.dashTime=0; p.stamina=std::min(100.f,p.stamina+22); }
            p.position=counter.caster;
            p.facing=counter.facing;
            p.verticalSpeed=0;
            if (!counter.hit && counter.source<enemies.size()) {
                Enemy& attacker=enemies[counter.source];
                counter.target.x=attacker.x;
                if (defenseTime>=ReturnImpact) {
                    counter.hit=true;
                    if (attacker.hp>0) damage(attacker,counter.damage);
                    burst(counter.target,-counter.facing,18,85);
                }
            }
            if (p.perfectTime<=0) setDefense(Defense::Idle);
            return;
        }
        if (p.dodging() || blink.active() || p.staggered()) { setDefense(Defense::Idle); return; }
        defenseTime+=dt;
        if (p.blocking) {
            if (defense!=Defense::Barrier) setDefense(Defense::Barrier);
            return;
        }
        if (defense==Defense::Barrier) setDefense(Defense::Idle);
        if (paidPress && defense==Defense::Idle) setDefense(Defense::Raising);
        if (defense==Defense::Raising) {
            if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT)) setDefense(Defense::Predict);
            else if (p.guardTime>=.16f) setDefense(Defense::Idle);
        } else if (defense==Defense::Predict && defenseTime>=PredictWindow) setDefense(Defense::Recover);
        else if (defense==Defense::Recover && defenseTime>=MissRecovery) setDefense(Defense::Idle);
    }

    int walkFrame() const { return int(walkTime*10)%walk.frames; }

    void drawDefense(const Player& p,Rectangle sprite) const {
        int frame=4+int(idleTime*8)%8;
        if (defense==Defense::Raising) frame=std::min(3,int(defenseTime*40));
        if (defense==Defense::Recover) frame=3-std::min(3,int(defenseTime/MissRecovery*4));
        // Columns follow the normal stride. Rows 0-3 raise/lower the arms, row 4 holds.
        if (flying) flightGuard.draw(frame,p.facing,sprite);
        else if (p.position.y<DeckY-GroundOffset) airGuardArt.draw(frame,p.facing,sprite);
        else if (walking && defense!=Defense::Return)
            guardWalkArt.draw(walkFrame(),p.facing,sprite,std::min(frame,4));
        else guardArt.draw(frame,p.facing,sprite);
        if (defense==Defense::Barrier) {
            Vector2 c=shieldCenter(p);
            barrierArt.draw(int(idleTime*32)%16,p.facing,{c.x-20.5f,c.y-38,41,76});
        }
        if (defense!=Defense::Return) return;
        float t=defenseTime;
        float size=42*ease((t+.015f)/.09f)*(1-ease((t-.37f)/.23f));
        for (Vector2 gate:{counter.entry,counter.exit})
            portalArt.draw(int(t*36)%16,p.facing,{gate.x-size*.32f,gate.y-size*.5f,size*.64f,size});
        bool emerging=t>=.18f;
        if (t>=ReturnImpact || (t>.15f && !emerging)) return;
        Vector2 start=emerging?counter.exit:counter.incoming;
        Vector2 end=emerging?counter.target:counter.entry;
        Vector2 head=mixPoint(start,end,emerging?(t-.18f)/(ReturnImpact-.18f):t/.15f);
        float dx=end.x-start.x,dy=end.y-start.y;
        if (std::abs(dx)+std::abs(dy)<.01f) dx=-counter.facing;
        float length=std::max(1.f,std::sqrt(dx*dx+dy*dy));
        Vector2 tail{head.x-12*dx/length,head.y-12*dy/length};
        if (counter.projectile) {
            DrawLineEx(tail,head,2,Color{117,77,54,255});
            DrawCircleV(head,2,Color{255,223,143,255});
        } else {
            float angle=std::atan2(dy,dx)*RAD2DEG;
            DrawRing(head,8,11,angle-55,angle+55,16,Color{255,221,138,255});
            DrawLineEx(tail,head,2,Color{255,246,211,255});
        }
    }

    void advanceClosing(float dt) {
        if (!closing.active()) return;
        closing.time+=dt;
        if (closing.time>=BlinkTime+CloseTime) closing.time=-1;
    }

    void beginBlink(const Player& p,float dt) {
        blink.dir=p.facing;
        blink.start=haveMotion?lastMotion.position.x:std::max(SideMargin,std::min(WorldWidth-SideMargin,p.position.x-320*p.facing*dt));
        blink.y=haveMotion?lastMotion.position.y:p.position.y;
        if (p.verticalSpeed<0 && blink.y>=DeckY-GroundOffset) blink.y=p.position.y;
        blink.airborne=blink.y<DeckY-GroundOffset || p.verticalSpeed<0;
        blink.end=std::max(SideMargin,std::min(WorldWidth-SideMargin,blink.start+blink.dir*BlinkDistance));
        float inset=std::min(18.f,std::abs(blink.end-blink.start)*.2f);
        blink.entry=blink.start+blink.dir*inset;
        blink.exit=blink.end-blink.dir*inset;
        blink.time=0;
    }

    void advanceBlink(Player& p,float dt) {
        blink.time=std::min(BlinkTime,blink.time+dt);
        float enter=ease((blink.time-OpenTime)/EnterTime);
        float emerge=ease((blink.time-OpenTime-EnterTime-TransitTime)/ExitTime);
        float clearance=std::min(22.f,std::abs(blink.end-blink.start)*.24f);
        if (blink.time<OpenTime+EnterTime+TransitTime)
            p.position.x=blink.start+(blink.entry+blink.dir*clearance-blink.start)*enter;
        else
            p.position.x=blink.end+(blink.exit-blink.dir*clearance-blink.end)*(1-emerge);
        p.position.y=std::max(12.f,blink.y-6.f*enter*(1-emerge));
        p.verticalSpeed=0;
        p.facing=blink.dir;
        p.dashTime=DashHold; // Shared damage and targeting use Player::dodging().
        if (blink.time>=BlinkTime) {
            p.dashTime=0;
            closing=blink;
            blink.time=-1;
        }
    }

    void drawPortals(const Blink& b) const {
        if (!b.active()) return;
        int frame=int(b.time*32)%16;
        float shrink=1-ease((b.time-BlinkTime)/CloseTime);
        for (int i=0;i<2;i++) {
            float size=64*ease((b.time-.035f*i)/(OpenTime-.035f*i))*shrink;
            if (size<1) continue;
            float x=i?b.exit:b.entry;
            float width=size*.68f;
            portalArt.draw((frame+5*i)%16,b.dir,{x-width/2,b.y-4-size/2,width,size});
        }
    }

    void drawBlinkSprite(Rectangle sprite) const {
        float t=blink.time;
        int frame=0;
        float visible=1;
        bool entering=t<OpenTime+EnterTime;
        if (t<OpenTime) {
            int circle=std::min(8,int(t/OpenTime*9));
            frame=blink.dir>0?circle:(8-circle)%8; // Preserve screen-space counterclockwise rotation after mirroring.
        } else if (entering) {
            float u=fraction((t-OpenTime)/EnterTime);
            frame=9+std::min(3,int(u*4));
            visible=1-ease(u);
        } else if (t<OpenTime+EnterTime+TransitTime) return;
        else {
            float u=fraction((t-OpenTime-EnterTime-TransitTime)/ExitTime);
            frame=12+std::min(3,int(u*4));
            visible=ease(u);
        }
        // Wipe across the 128-pixel body area so the head enters before the trailing cloak.
        float cut=64+128*(entering?visible:1-visible);
        float lo=entering?0:cut, hi=entering?cut:256;
        float screenStart=blink.dir>0?lo:256-hi;
        Rectangle src{frame*256.f+lo,0,(hi-lo)*blink.dir,256};
        Rectangle dst{sprite.x+screenStart*Scale,sprite.y,(hi-lo)*Scale,sprite.height};
        const Sheet& pose=flying ? flightDash : (blink.airborne ? airDashArt : dashArt);
        DrawTexturePro(pose.texture,src,dst,{0,0},0,WHITE);
    }

    void updateFlight(Player& p,float dt) {
        // movePlayer already applied jumping, gravity and A/D. Integrate from the
        // previous pose once, so a diagonal input never adds a second horizontal step.
        const Vector2 from=haveMotion?lastMotion.position:p.position;
        int dx=int(IsKeyDown(KEY_D))-int(IsKeyDown(KEY_A));
        int dy=int(IsKeyDown(KEY_S))-int(IsKeyDown(KEY_W));
        if (p.staggered()) dx=dy=0;
        float step=FlightSpeed*dt*(p.blocking ? .5f : 1.f);
        if (dx && dy) step*=.70710678f;
        if (haveMotion)
            p.position.x=std::max(SideMargin,std::min(WorldWidth-SideMargin,from.x+dx*step));
        p.verticalSpeed=0;
        if (from.y>FlightBottom) p.position.y=std::max(FlightBottom,from.y-step);
        else p.position.y=std::max(FlightTop,std::min(FlightBottom,from.y+dy*step));
        if (dt>0) gliding=p.position.x!=from.x;
    }

    void releaseHeal(Player& p) {
        p.skills[SkillE].start(HealCooldown);
        pulseAge=0;
        pulseCenter=p.position;
        restorations.clear();
        auto restore=[&](Player& target) {
            if (target.hp<=0 || target.hp>=100) return;
            float dx=target.position.x-pulseCenter.x, dy=target.position.y-pulseCenter.y;
            if (dx*dx+dy*dy>HealRadius*HealRadius) return;
            int amount=std::min(HealAmount,100-target.hp);
            target.hp+=amount;
            restorations.push_back({target.position,amount});
        };
        restore(p);
        for (auto it=p.teammates.begin();it!=p.teammates.end();++it) {
            Player* ally=*it;
            if (ally && ally!=&p && std::find(p.teammates.begin(),it,ally)==it) restore(*ally);
        }
    }

    void drawHealingField(const Player& p) const {
        if (healCast>=0 && healCast<HealRelease) {
            float t=healCast/HealRelease;
            healingSeal(p.position,HealRadius,-t*.35f,t*.55f);
            for (int i=0;i<24;i++) {
                float distance=std::fmod(i*.37f+1-t,1.f);
                Vector2 point=radial(p.position,16+distance*84,i*2.4f+t*2);
                DrawCircleV(point,1.5f,Fade(HealGreen,1-distance));
            }
        }
        if (pulseAge<0) return;
        float fade=1-ease((pulseAge-.32f)/.65f);
        float r=HealRadius*ease(pulseAge/.36f);
        healingSeal(pulseCenter,HealRadius,-.35f-pulseAge*.55f,fade);
        if (r>6) {
            for (int i=1;i<=5;i++)
                DrawRing(pulseCenter,std::max(0.f,r-7*i),r,0,360,100,Fade(HealGreen,.10f*fade));
            DrawRing(pulseCenter,r-6,r,0,360,100,Fade(HealGreen,fade*.75f));
            DrawRing(pulseCenter,r-2,r,0,360,100,Fade(HealHighlight,fade));
        }
        for (int i=0;i<48;i++) {
            Vector2 pos=radial(pulseCenter,r*(.35f+.63f*std::fmod(i*.618f,1.f)),i*2.4f);
            pos.y-=pulseAge*22;
            if (i%5==0 && r>90) healingCross(pos,3,fade);
            else DrawLineEx(pos,{pos.x,pos.y+2+i%5},1.5f,Fade(HealGreen,fade));
        }
    }

    void drawHealingLight(const Player& p) const {
        if (healCast>=0) {
            // Two loose streams of sparks following the raised fingertips.
            float lift=ease(healCast/.31f), fade=1-ease((healCast-HealRelease)/.20f);
            for (int i=0;i<22;i++) {
                float age=std::fmod(healCast*2.6f+i*.618f,1.f);
                float spread=(i%2 ? 3.f : 0.f)+age*(6+14*std::sin(i*2.4f));
                float x=p.position.x+p.facing*(12+7*lift+spread);
                float y=p.position.y-3-14*lift+(i%2)*5-age*(14+i%13);
                float alpha=fade*ease(healCast/.12f)*(1-age*age);
                DrawRectangle(int(x),int(y),2,2+i%3,Fade(i%4 ? HealGreen : HealHighlight,alpha));
            }
        }
        if (pulseAge<0) return;
        float fade=1-ease((pulseAge-.55f)/.55f);
        for (const Restoration& hit:restorations) {
            Vector2 pos=hit.position;
            for (int i=0;i<8;i++) {
                float phase=std::fmod(pulseAge+i/8.f,1.f);
                float x=pos.x+(i%2?1:-1)*(28+4*std::sin(phase*2*PI));
                healingCross({x,pos.y+20-55*phase},3.5f,fade*std::sin(phase*PI));
            }
            const char* label=TextFormat("+%d",hit.amount);
            int x=int(pos.x)-MeasureText(label,12)/2,y=int(pos.y-36-pulseAge*20);
            DrawText(label,x+1,y+1,12,Fade({14,52,5,255},fade));
            DrawText(label,x,y,12,Fade(HealGreen,fade));
        }
    }

    void holdCastPosition(Player& p, float dt) const {
        if (p.dodging()) {
            // Shared movement just accepted Shift. Undo its cost and restore the
            // normal stamina regeneration skipped on that frame.
            p.dashTime = 0;
            p.stamina = std::min(100.f, p.stamina + 22.f + 16.f*dt);
        }
        if (flying || !haveMotion) return; // Only non-flight casts lock movement.
        p.position.x = lastMotion.position.x;
        p.facing = lastMotion.facing;
        const float ground = DeckY - GroundOffset;
        if (lastMotion.position.y >= ground) {
            p.position.y = ground;
            p.verticalSpeed = 0;
        } else if (IsKeyDown(KEY_S)) {
            // Ignore fast-fall input; an airborne cast still follows normal gravity.
            p.verticalSpeed = lastMotion.verticalSpeed + 510.f*dt;
            p.position.y = std::max(12.f, std::min(ground,lastMotion.position.y + p.verticalSpeed*dt));
            if (p.position.y >= ground) p.verticalSpeed = 0;
        }
    }

    Vector2 origin(const Player& p) const {
        const float x[] = {17,18,8}, y[] = {0,-3,0};
        return {std::max(0.f,std::min(WorldWidth,p.position.x+castDir*x[stage])), p.position.y+y[stage]};
    }
    void begin(const Player& p) {
        stage = nextStage;
        nextStage = (stage+1)%3;
        castDir = p.facing;
        castTime = 0;
        released = false;
    }
    void burst(Vector2 at, int dir, int n, float speed) {
        for (int i=0;i<n;i++) {
            float angle = GetRandomValue(0,359)*DEG2RAD;
            float v = speed * GetRandomValue(40,100)/100.f;
            embers.push_back({at,{dir*v*.3f+std::cos(angle)*v,std::sin(angle)*v},0,GetRandomValue(12,28)/100.f});
        }
    }
    void fire(const Player& p) {
        released = true;
        Vector2 at = origin(p);
        burst(at,castDir,stage==2?18:8,stage==2?95.f:55.f);
        if (stage==2) {
            beam.time = .12f;
            beam.struck.clear();
        } else {
            missiles.push_back({at,castDir,Casts[stage].damage,MissileRange,0,0,p.position.x});
        }
    }
    void advanceMissiles(std::vector<Enemy>& enemies, float dt) {
        for (Missile& m : missiles) {
            float travel = std::min(m.remaining,std::min(MissileSpeed*dt,distanceToEdge(m.tip.x,m.dir)));
            float end = m.tip.x+m.dir*travel;
            Enemy* nearest = nullptr;
            float best = std::numeric_limits<float>::max();
            for (Enemy& e : enemies) {
                if (!touches(e,m.sweepFrom,end,m.tip.y,2)) continue;
                float along = (e.x-m.sweepFrom)*m.dir;
                if (along<best) { best=along; nearest=&e; }
            }
            if (nearest) {
                damage(*nearest,m.damage);
                burst({nearest->x,m.tip.y},m.dir,11,64);
                m.remaining=0;
                continue;
            }
            m.tip.x=end;
            m.sweepFrom=end;
            m.age+=dt;
            m.remaining-=travel;
            if (distanceToEdge(end,m.dir)<.01f) m.remaining=0;
            m.trailTime+=dt;
            if (m.trailTime>=.025f) {
                burst({end-m.dir*8,m.tip.y},-m.dir,2,28);
                m.trailTime-=.025f;
            }
        }
        missiles.erase(std::remove_if(missiles.begin(),missiles.end(),[](const Missile& m){return m.remaining<=0;}),missiles.end());
    }
    void advanceBeam(const Player& p, std::vector<Enemy>& enemies, float dt) {
        if (beam.time<=0) return;
        Vector2 at=origin(p);
        float end=at.x+castDir*std::min(BeamRange,distanceToEdge(at.x,castDir));
        beam.struck.resize(enemies.size(),false);
        for (size_t i=0;i<enemies.size();i++) {
            if (beam.struck[i] || !touches(enemies[i],p.position.x,end,at.y,3)) continue;
            beam.struck[i]=true;
            damage(enemies[i],Casts[2].damage);
            burst({enemies[i].x,at.y},castDir,16,85);
        }
        beam.time=std::max(0.f,beam.time-dt);
    }

public:
    GuardResult intercept(Player& p,const IncomingAttack& attack,const Enemy& source) override {
        if (p.hp<=0 || p.dodging() || p.perfectTime>0) return GuardResult::PassThrough;
        bool predict=defense==Defense::Predict && attack.windup<=LookAhead;
        bool shield=defense==Defense::Barrier && p.blocking && p.stamina>=10 && attack.windup<=0;
        if (!predict && !shield) return GuardResult::PassThrough;
        Vector2 end=attack.to, contact{};
        if (predict && attack.projectile) {
            end.x+=attack.velocity.x*LookAhead;
            end.y+=attack.velocity.y*LookAhead;
        }
        if (!shieldContact(p,attack.from,end,contact)) return GuardResult::PassThrough;
        if (shield) {
            p.stamina-=10;
            ++p.blockedHits;
            burst(contact,p.facing,20,78);
        } else {
            setDefense(Defense::Return);
            p.perfectTime=ReturnTime;
            p.verticalSpeed=0;
            counter.source=attack.source;
            counter.damage=attack.damage;
            counter.projectile=attack.projectile;
            counter.hit=false;
            counter.caster=p.position;
            counter.facing=p.facing;
            counter.incoming=attack.from;
            // The shield catches at its outer rim. A return portal sits nearer the
            // hands so even a point-blank sword strike visibly travels into it.
            float reach=std::min(16.f,std::abs(contact.x-p.position.x));
            counter.entry={p.position.x+reach*p.facing,contact.y};
            counter.target={source.x,DeckY-17};
            counter.exit={std::max(3.f,std::min(WorldWidth-3,source.x-source.facing*24)),counter.target.y};
            burst(counter.entry,p.facing,9,48);
            burst(counter.exit,source.facing,7,44);
        }
        return GuardResult::Intercepted;
    }

    void updateDead(Player&,float dt) override {
        flying=gliding=false;
        healCast=pulseAge=-1;
        advanceClosing(dt);
    }

    void update(Player& p,std::vector<Enemy>& enemies,float dt) override {
        idleTime=std::fmod(idleTime+dt,1.f);
        if (seenHits >= 0 && p.hurtHits != seenHits) {
            // Hurt: cancel the cast, but the combo can go on after the stagger.
            healCast=-1;
            if (stage >= 0) comboTime = ComboWindow;
            stage = -1;
            buffered = 0;
            beam.time = 0;
        }
        seenHits = p.hurtHits;
        updateDefense(p,enemies,dt);
        if (IsKeyPressed(KEY_Q) && !p.staggered() && p.skills[SkillQ].ready()) {
            flying=!flying;
            gliding=false;
            p.skills[SkillQ].readyAge=0; // Flash the slot on each toggle, without a cooldown.
        }
        const bool guarding=defense!=Defense::Idle;
        if (pulseAge>=0) {
            pulseAge+=dt;
            if (pulseAge>=1.1f) pulseAge=-1;
        }
        if (guarding || blink.active() || p.dodging() || p.staggered()) healCast=-1;
        else if (IsKeyPressed(KEY_E) && p.skills[SkillE].ready() && stage<0 && healCast<0)
            healCast=0;
        const bool clicked = p.attackPressed && !guarding && healCast<0;
        const bool continuingDodge = p.dodging() && (lastMotion.dodging || !IsKeyPressed(KEY_LEFT_SHIFT));
        const bool casting = !guarding && !blink.active() && !p.blocking && !continuingDodge && (stage>=0 || clicked || healCast>=0);
        if (casting) holdCastPosition(p,dt);
        advanceClosing(dt);
        if (!casting && p.dashTime>DashHold && IsKeyPressed(KEY_LEFT_SHIFT)) {
            if (blink.active()) p.stamina=std::min(100.f,p.stamina+22.f);
            else beginBlink(p,dt);
        }
        bool blinking=blink.active();
        if (blinking) advanceBlink(p,dt);
        else if (flying && defense!=Defense::Return) updateFlight(p,dt);
        if (healCast>=0) {
            float previous=healCast;
            healCast+=dt;
            if (previous<HealRelease && healCast>=HealRelease) releaseHeal(p);
            if (healCast>=HealDuration) healCast=-1;
        }
        // Stop stepping at the arena edges and keep the current foot planted during hit stop.
        if (dt>0) {
            walking=!flying && !blinking && !casting && !p.dodging() && !p.staggered() && p.position.y>=DeckY-GroundOffset
                && (IsKeyDown(KEY_D)!=IsKeyDown(KEY_A)) && (!haveMotion || p.position.x!=lastMotion.position.x);
            walkTime=walking?std::fmod(walkTime+dt,.6f):0;
        }
        lastMotion = {p.position,p.verticalSpeed,p.facing,p.dodging()};
        haveMotion = true;
        if (guarding || p.blocking || blinking || p.dodging()) {
            stage=-1;
            nextStage=buffered=0;
            beam.time=0;
        } else {
            if (clicked) {
                if (stage<0) begin(p);
                else buffered=std::min(buffered+1,2);
            }
            if (stage>=0) {
                const Cast& c=Casts[stage];
                castTime+=dt;
                if (!released && castTime>=c.releaseFrame*c.frameTime) fire(p);
                if (castTime>=c.frames*c.frameTime+c.recovery) {
                    stage=-1;
                    comboTime=ComboWindow;
                    if (buffered) { --buffered; begin(p); }
                }
            } else {
                comboTime=std::max(0.f,comboTime-dt);
                if (comboTime<=0) nextStage=0;
            }
        }
        if (dt<=0) return;
        advanceMissiles(enemies,dt);
        advanceBeam(p,enemies,dt);
        for (Ember& e : embers) {
            e.age+=dt; e.pos.x+=e.velocity.x*dt; e.pos.y+=e.velocity.y*dt; e.velocity.y+=65*dt;
        }
        embers.erase(std::remove_if(embers.begin(),embers.end(),[](const Ember& e){return e.age>=e.life;}),embers.end());
    }

    void draw(const Player& p) const override {
        Rectangle sprite{std::round((p.position.x-128*Scale)*3)/3,
                         std::round((p.position.y+GroundOffset-FootRow*Scale)*3)/3,256*Scale,256*Scale};
        drawHealingField(p);
        drawPortals(closing);
        drawPortals(blink);
        if (blink.active()) drawBlinkSprite(sprite);
        else if (defense!=Defense::Idle && p.hp>0) drawDefense(p,sprite);
        else if (healCast>=0) {
            int row=flying?2:(p.position.y<DeckY-GroundOffset?1:0);
            healArt.draw(std::min(11,int(healCast*12/HealDuration)),p.facing,sprite,row);
        }
        else if (stage>=0) {
            const Cast& c=Casts[stage];
            const auto& poses=flying?airCasts:casts;
            poses[stage]->draw(std::min(c.frames-1,int(castTime/c.frameTime)),castDir,sprite);
            Vector2 at=origin(p);
            if (!released || beam.time>0) {
                float charge=std::min(1.f,castTime/(c.frameTime*c.releaseFrame));
                float size=(stage==2?25.f:14.f)*(.35f+.65f*charge);
                sealArt.draw(int(castTime*42)%8,castDir,{at.x-size/2,at.y-size/2,size,size});
            }
            if (beam.time>0) {
                float length=std::min(BeamRange,distanceToEdge(at.x,castDir));
                float height=19*std::min(1.f,beam.time/.035f);
                beamArt.draw(int((.12f-beam.time)*64)%8,castDir,
                    {castDir>0?at.x:at.x-length,at.y-height/2,length,height});
            }
        } else if (flying) {
            const Sheet& pose=gliding?glide:hover;
            sprite.y+=std::sin(idleTime*2*PI)*1.25f;
            pose.draw(int(idleTime*8)%8,p.facing,sprite);
        } else if (walking) walk.draw(walkFrame(),p.facing,sprite);
        else {
            const Sheet& pose=p.position.y<DeckY-GroundOffset?air:idle;
            pose.draw(int(idleTime*8)%8,p.facing,sprite);
        }

        drawHealingLight(p);
        for (const Missile& m : missiles) {
            float width=26;
            boltArt.draw(int(m.age*30)%8,m.dir,{m.dir>0?m.tip.x-width:m.tip.x,m.tip.y-6,width,12});
        }
        for (const Ember& e : embers) {
            float opacity=1-e.age/e.life;
            Color color=e.age<.05f?Color{255,250,192,255}:Color{255,183,46,255};
            DrawLineEx(e.pos,{e.pos.x-e.velocity.x*.035f,e.pos.y-e.velocity.y*.035f},1.1f,Fade(color,opacity));
        }
    }
};
RegisterCharacter<SorcererSupreme> registration("sorcerer_supreme");
}

