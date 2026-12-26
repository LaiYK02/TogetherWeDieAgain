#include "character.h"
#include "audio.h"
#include "terrain.h"
#include <array>
#include <cmath>
#include <limits>
#include <string>

namespace {
void spellSound(const char* name,float gain=.49f,float pitch=1.f) {
    std::string path=std::string("sorcerer_supreme/sounds/")+name+".wav";
    playHeroSfx(path.c_str(),gain,pitch);
}
void timeSound(int seconds) {
    if(!seconds) spellSound("resume",.63f);
    else spellSound("tick",.29f,seconds%2?1.15f:.92f);
}
constexpr float Scale = 0.375f, FootRow = 192, GroundOffset = 22;
constexpr float DeckY = 264, WorldWidth = 640, SkullHeight = 32, SkullHalfWidth = 9;
// DeckY and GroundY are the pier. Levels answer through terrain().
constexpr float BindHeight = 130; // Reach of R above and below, in levels
constexpr float FlightClearance = 8; // Between the feet and the ground. terrain() has the upper limit.
constexpr float FlightSpeed = 110, SideMargin = 17;
constexpr float KnockWindow=2.2f, HurtDuration=.22f, GroundY=DeckY-GroundOffset;
constexpr int KnockDamage=16;
struct FlightHit { float age; int damage; };
// Rows 4 and 5: the feet, then knees, then hands support the body.
// Offset the drawing in sprite pixels to keep each contact planted.
struct CollapsePose { float start, forward; };
constexpr std::array<CollapsePose,16> Collapse{{
    {0,0}, {.07f,0}, {.13f,1}, {.19f,2}, {.24f,4}, {.28f,7}, {.32f,11}, {.36f,13},
    {.40f,15}, {.46f,16}, {.52f,18}, {.57f,22}, {.61f,28}, {.66f,29}, {.72f,30}, {.79f,30}
}};
struct Flake {
    Vector2 offset;
    Color color;
    float detach,seed;
};

// Sample the resting pose and the airborne recoil pose in two-pixel clusters.
// Each fragment follows the body only until its own patch breaks away.
std::vector<Flake> ashMask(Image image,bool airborne) {
    std::vector<Flake> out;
    if (!image.data) return out;
    unsigned random=137;
    auto noise=[&]() {
        random=1664525u*random+1013904223u;
        return (random>>8)/16777216.f;
    };
    for (int y=64;y<192;y+=2) for (int x=64;x<192;x+=2) {
        Color c=GetImageColor(image,(airborne?3:7)*256+x,(airborne?3:5)*256+y);
        if (!c.a) continue;
        float sweep=airborne?(y-64)/128.f:(x-64)/128.f;
        float patch=.07f*std::sin(x*.23f+y*.14f)+.045f*std::cos(y*.36f-x*.12f);
        float detach=std::max(.01f,std::min(.99f,.12f+.65f*sweep+patch+.22f*(noise()-.5f)));
        out.push_back({{(x-127)*Scale,(y+1-FootRow)*Scale+GroundOffset},c,detach,noise()});
    }
    return out;
}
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
    float visualAge = 0;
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

// Height of a standing caster's centre at this point
float standHeight(Vector2 from) { return terrain().floorBelow(from)-GroundOffset; }
bool touches(const Enemy& e, size_t index, float start, float end, float y, float radius) {
    const float feet = terrain().enemyY(index)+GroundOffset;
    return e.hp > 0 && y+radius >= feet-SkullHeight && y-radius <= feet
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
constexpr float BindReach=260, BindRelease=.32f, BindCast=.64f, BindTime=3.f, BindCooldown=12;
constexpr int BindTicks=6, BindTickDamage=5;
constexpr float BindInterval=BindTime/BindTicks;
constexpr Color Wine{76,0,35,255}, Crimson{255,5,43,255}, SealGold{255,192,48,255}, Glint{255,244,210,255};

// Each stroke follows a three-column, five-row grid (ABC, DEF, GHI, JKL, MNO).
// Spaces lift the pen. The top of each letter points out from the ring.
void sealScript(Vector2 c,float radius,float phase,float alpha,bool small) {
    static constexpr const char* letters[]={
        "BN AEC HL", "MG BFH HN", "AFGIO", "BN DBF JHL",
        "ANG CI", "AEN CK GHI", "DBFHDM", "AGLC HN",
        "BN AHF JK", "BGM BIO DF", "AECHN JL", "AGI CO EK"
    };
    int count=small?8:12;
    float unit=radius*.108f;
    for(int i=0;i<count;i++) {
        float angle=phase+i*2*PI/count;
        Vector2 center=radial(c,radius*.656f,angle);
        Vector2 out{unit*std::cos(angle),unit*std::sin(angle)};
        Vector2 prev{};
        bool pen=false;
        Color ink=Fade(std::cos(angle*2+phase*3)>.56f?Glint:SealGold,alpha);
        for(const char* s=letters[i];*s;s++) {
            if(*s==' ') { pen=false; continue; }
            int index=*s-'A';
            float x=(index%3-1)*1.28f, y=2-index/3;
            Vector2 point{center.x+y*out.x-x*out.y,center.y+y*out.y+x*out.x};
            if(pen) DrawLineEx(prev,point,unit*.70f,ink);
            prev=point;
            pen=true;
        }
    }
}

void crimsonSeal(Vector2 c,float radius,float t,float alpha,bool small) {
    if (radius<.5f) return;
    DrawCircleV(c,radius*1.22f,Fade(Crimson,.2f*alpha));
    DrawCircleV(c,radius,Fade(Wine,.94f*alpha));
    DrawRing(c,radius*.89f,radius,0,360,36,Fade(Crimson,alpha));
    DrawRing(c,radius*.97f,radius*1.04f,0,360,36,Fade(SealGold,alpha));
    DrawRing(c,radius*.30f,radius*.37f,0,360,32,Fade(SealGold,alpha));
    sealScript(c,radius,t*.33f,alpha,small);
    for(int i=0;i<3;i++) {
        float angle=i*120+t*RAD2DEG;
        DrawRing(c,radius*1.10f,radius*1.17f,-angle,-angle+48,8,Fade(SealGold,alpha));
    }
    DrawCircleV(c,radius*.31f,Fade(Crimson,alpha));
    DrawCircleV(c,radius*.14f,Fade(Glint,alpha));
}

// A stepped noise clock keeps the lightning sharp and freezes it during hit stop.
float arcNoise(unsigned seed) {
    seed^=seed>>16;
    seed*=0x7feb352du;
    seed^=seed>>15;
    return (seed&1023)/511.5f-1;
}

void liveWire(Vector2 a,Vector2 b,float alpha,float width=1) {
    DrawLineEx(a,b,5*width,Fade(Crimson,alpha*.18f));
    DrawLineEx(a,b,2.35f*width,Fade(Crimson,alpha));
    DrawLineEx(a,b,.85f*width,Fade(Glint,alpha));
}

void lightning(Vector2 a,Vector2 b,unsigned seed,float alpha,float floor=DeckY) {
    Vector2 prev=a;
    float dx=b.x-a.x,dy=b.y-a.y;
    float scale=3.4f/std::max(1.f,std::hypot(dx,dy));
    for(int i=1;i<=8;i++) {
        float u=i/8.f;
        float offset=i==8?0:scale*arcNoise(seed+i);
        Vector2 point{a.x+dx*u-dy*offset,a.y+dy*u+dx*offset};
        point.y=std::min(point.y,floor-1);
        liveWire(prev,point,alpha);
        if(i==3 || i==6) {
            float sign=offset>0?1.f:-1.f;
            Vector2 fork{point.x-dy*scale*sign+dx*.09f,point.y+dx*scale*sign+dy*.09f};
            fork.y=std::min(fork.y,floor-1);
            liveWire(point,fork,alpha*.86f,.62f);
            liveWire(fork,{fork.x+dx*.19f,std::min(fork.y+dy*.19f,floor-1)},alpha*.75f,.45f);
        }
        prev=point;
    }
}

void drawBinding(float x,float remaining) {
    float t=BindTime-remaining, snap=ease(t/.18f), release=1-ease(remaining/.22f);
    float alpha=ease(t/.08f)*(1-release);
    unsigned tick=unsigned(t*16)+unsigned(x)*37;
    Vector2 c{x,DeckY-17};
    float pulse=1-ease(std::fmod(t,BindInterval)/.14f);
    for(int side:{-1,1}) {
        Vector2 anchor{x+side*(17+10*(1-snap)+8*release),c.y-3};
        Vector2 foot{x-side*9,DeckY-3};
        float intensity=.78f+.22f*arcNoise(tick+side);
        Vector2 tip{anchor.x+(foot.x-anchor.x)*snap,anchor.y+(foot.y-anchor.y)*snap};
        lightning(anchor,tip,tick*29+side*97,alpha*intensity);
        if(tick%5<2 || t<.33f || release>0)
            lightning(anchor,{x+side*18,c.y-16},tick*17+side,alpha*.85f);
        crimsonSeal(anchor,7.6f+1.1f*pulse,side*t*3,alpha,true);
        liveWire({foot.x-4,foot.y},{foot.x+4,foot.y},alpha*snap);
    }
    if(t>.18f && t<.36f) {
        float u=(t-.18f)/.18f;
        DrawRing(c,10+15*u,12+15*u,0,360,48,Fade(Crimson,1-u));
        DrawRing(c,12+15*u,13+15*u,0,360,48,Fade(SealGold,1-u));
    }
    // Radial shards on lock and break, with sparse crackle between them.
    float burst=release>0?release:ease((t-.16f)/.26f);
    for(int i=0;i<22;i++) {
        if(burst>=1 && arcNoise(tick*19+i)<.68f) continue;
        float a=i*2.4f, r=13+(burst<1?burst*(9+i%13):5*arcNoise(tick+i));
        if(radial(c,r+5,a).y>=DeckY) continue;
        liveWire(radial(c,r,a),radial(c,r+(burst<1?5:2),a),
                 burst<1?4*burst*(1-burst):alpha*.7f,.64f);
    }
}

constexpr float StopDuration=7, EyeCooldown=45, EyeOpen=.55f, EyeCast=.91f;
constexpr int EyeDamage=60;
constexpr Color Jade{18,248,132,255}, Mint{176,255,204,255}, Pine{2,39,37,255};

void timeEye(Vector2 c,float size,float alpha) {
    for(int side:{-1,1}) {
        Vector2 last{c.x-size,c.y};
        for(int i=1;i<=20;i++) {
            float u=i/20.f;
            Vector2 tip{c.x+size*(2*u-1),c.y+side*size*.5f*std::sin(u*PI)};
            DrawLineEx(last,tip,size*.14f,Fade(Pine,alpha));
            DrawLineEx(last,tip,size*.065f,Fade(SealGold,alpha));
            last=tip;
        }
    }
    DrawCircleV(c,size*.43f,Fade(Jade,alpha));
    DrawRing(c,size*.30f,size*.38f,0,360,24,Fade(Mint,alpha));
    DrawPoly(c,4,size*.24f,0,Fade(Pine,alpha));
    DrawCircleV(c,size*.10f,Fade(WHITE,alpha));
}

void drawStoppedWorld(float remaining) {
    float age=StopDuration-remaining;
    float fade=ease(age/.25f)*ease(remaining/.38f);
    DrawRectangle(0,0,640,360,Fade(Pine,.59f*fade));
    Vector2 c{320,88};
    float r=69+10*(1-fade);
    DrawCircleV(c,r,Fade(Pine,.38f*fade));
    DrawRing(c,r-1,r,0,360,100,Fade(Jade,fade*.70f));
    DrawRing(c,r-17,r-16,0,360,100,Fade(Jade,fade*.46f));
    // The outer ring drains clockwise. The hands rewind independently.
    DrawRing(c,r+3,r+6,-90,-90+360*remaining/StopDuration,100,Fade(Jade,fade*.85f));
    const char* hours[]={"XII","I","II","III","IV","V","VI","VII","VIII","IX","X","XI"};
    for(int i=0;i<60;i++) {
        float a=i*PI/30-PI/2;
        DrawLineEx(radial(c,r-2,a),radial(c,r-(i%5?5:8),a),1,Fade(Mint,fade*.74f));
        if(i%5==0) {
            Vector2 p=radial(c,r-12,a);
            const char* s=hours[i/5];
            DrawText(s,int(p.x)-MeasureText(s,10)/2,int(p.y)-5,10,Fade(Mint,fade));
        }
    }
    for(int i=0;i<2;i++) {
        float a=-PI/2-age*(i?2*PI:2*PI/StopDuration);
        DrawLineEx(c,radial(c,i?49:36,a),i?1:2,Fade(Jade,fade*.76f));
    }
    timeEye(c,24,fade);
    const char* seconds=TextFormat("%d",int(std::ceil(remaining)));
    DrawText(seconds,int(c.x)-MeasureText(seconds,20)/2,int(c.y)+17,20,Fade(Mint,fade));
    for(int i=0;i<48;i++) {
        Vector2 q=radial(c,97+(i*43)%230,i*2.4f-age*.07f);
        DrawLineEx(q,{q.x,q.y-2-i%5},1,Fade(Jade,fade*.48f));
    }
}

void drawSpirit(float remaining,Texture2D body,Texture2D mask,Rectangle source,Rectangle dest,
                int stored,float fromCaster) {
    float age=StopDuration-remaining;
    float lift=ease(age/.48f)*ease(remaining/.64f);
    float drift=std::sin(age*2.8f+dest.x*.06f);
    Vector2 chest{dest.x+32,dest.y+30};
    float direction=(fromCaster>0)-(fromCaster<0);
    float room=direction>0?WorldWidth-SideMargin-chest.x:chest.x-SideMargin;
    float dx=direction*std::min(28+2.4f*drift,std::max(0.f,room))*lift;
    float dy=-(42.4f+2.4f*std::cos(age*3))*lift;
    Vector2 soul{chest.x+dx,chest.y+dy};
    DrawTexturePro(mask,source,dest,{0,0},0,Fade(Pine,.48f*lift));
    for(int i=0;i<14;i++) {
        float u=std::fmod(age*.79f+i*.618f,1.f);
        if(remaining<.64f) u=1-u;
        Vector2 point{chest.x+dx*u+std::sin(5*u+i*3.7f)*7*lift,chest.y+dy*u};
        DrawLineEx(point,{point.x,point.y+2+i%4},1,Fade(Jade,lift*std::sin(u*PI)));
    }
    // Use this enemy's live pose and facing, including a partially drawn bow.
    for(int i=1;i<=3;i++) {
        Rectangle trail=dest;
        trail.x+=dx*i/4; trail.y+=dy*i/4;
        DrawTexturePro(mask,source,trail,{0,0},0,Fade(Jade,.06f*i*lift));
    }
    dest.x+=dx; dest.y+=dy;
    for(int side:{-1,1}) {
        Rectangle edge=dest;
        edge.x+=side; edge.y-=1;
        DrawTexturePro(mask,source,edge,{0,0},0,Fade(Jade,.7f*lift));
    }
    DrawTexturePro(body,source,dest,{0,0},0,Fade(Mint,lift));
    DrawTexturePro(mask,source,dest,{0,0},0,Fade(Jade,.32f*lift));
    if(stored>0 && lift>.5f) {
        const char* s=TextFormat("%d",stored);
        int x=int(soul.x)-MeasureText(s,10)/2,y=int(soul.y)-30;
        DrawText(s,x+1,y+1,10,Pine);
        DrawText(s,x,y,10,Mint);
    }
    if(remaining<.64f) {
        float radius=24*lift+3;
        DrawRing(chest,radius-1,radius,0,360,36,Fade(Mint,1-lift));
    }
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
    std::array<Image,SkillCount+1> icons{};
    int bindingTicks=0;
    Sheet idle{"sorcerer_supreme_idle",16}, air{"sorcerer_supreme_air",8}, walk{"sorcerer_supreme_walking",12};
    // Ground and jump share casting poses. Q has its own crossed-leg sheets.
    Sheet first{"sorcerer_supreme_attack1",8,2}, second{"sorcerer_supreme_attack2",8,2}, third{"sorcerer_supreme_attack3",11,2};
    Sheet hover{"sorcerer_supreme_hover",8}, glide{"sorcerer_supreme_flight",8};
    Sheet flightGuard{"sorcerer_supreme_flight_guard",12}, flightDash{"sorcerer_supreme_flight_dash",16};
    Sheet airFirst{"sorcerer_supreme_air_attack1",8}, airSecond{"sorcerer_supreme_air_attack2",8}, airThird{"sorcerer_supreme_air_attack3",11};
    Sheet boltArt{"golden_missile",8}, beamArt{"golden_beam",8}, sealArt{"casting_seal",8};
    Sheet dashArt{"sorcerer_supreme_dash",16}, airDashArt{"sorcerer_supreme_air_dash",16}, portalArt{"blink_portal",16};
    Sheet guardArt{"sorcerer_supreme_guard",12}, airGuardArt{"sorcerer_supreme_air_guard",12};
    Sheet guardWalkArt{"sorcerer_supreme_guard_walk",12,5};
    Sheet barrierArt{"golden_barrier",16};
    Sheet hurtArt{"sorcerer_supreme_hurt",8,6};
    Texture2D flashMask{},vignette{};
    Vector2 hitPoint{};
    float impactAge=1;
    std::vector<FlightHit> flightHits;
    int previousHP=100;
    float hurtAge=HurtDuration, fallAge=-1, fallDuration=0;
    std::array<std::vector<Flake>,2> ashes;
    bool dying=false, airDeath=false;
    float deathY=GroundY, restY=GroundY; // From where to where the body falls
    Sheet healArt{"sorcerer_supreme_heal",12,3};
    float healCast=-1, pulseAge=-1;
    Vector2 pulseCenter{};
    std::vector<Restoration> restorations;
    Defense defense=Defense::Idle;
    float defenseTime=0;
    float raiseAge=0, lowerRemaining=0;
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
        bool dodging, grounded;
    } lastMotion{};
    bool haveMotion = false;

    void setDefense(Defense state) {
        if(state==Defense::Barrier) spellSound("shield",.34f);
        if(state==Defense::Recover) spellSound("miss",.25f);
        if(state==Defense::Return) spellSound("parry");
        if (state==Defense::Raising) raiseAge=0;
        if (state!=Defense::Idle) lowerRemaining=0;
        defense=state;
        defenseTime=0;
    }
    void updateDefense(Player& p,std::vector<Enemy>& enemies,float dt) {
        lowerRemaining=std::max(0.f,lowerRemaining-dt);
        if (defense==Defense::Raising || defense==Defense::Predict) raiseAge+=dt;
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
                counter.target={attacker.x,terrain().enemyY(counter.source)+5};
                if (defenseTime>=ReturnImpact) {
                    counter.hit=true;
                    spellSound("reflect");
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
        if (defense==Defense::Barrier) {
            setDefense(Defense::Idle);
            lowerRemaining=.12f; // Visual follow-through only. Other actions can interrupt it.
        }
        if (paidPress && defense==Defense::Idle) setDefense(Defense::Raising);
        if (defense==Defense::Raising) {
            if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT)) setDefense(Defense::Predict);
            else if (p.guardTime>=.16f) setDefense(Defense::Idle);
        } else if (defense==Defense::Predict && defenseTime>=PredictWindow) setDefense(Defense::Recover);
        else if (defense==Defense::Recover && defenseTime>=MissRecovery) setDefense(Defense::Idle);
    }

    int walkFrame() const { return int(walkTime*walk.frames)%walk.frames; }

    void drawDefense(const Player& p,Rectangle sprite) const {
        int frame=4+int(defenseTime*8)%8;
        if (defense==Defense::Idle) frame=std::min(3,int(lowerRemaining/.03f));
        if (defense==Defense::Raising || defense==Defense::Predict)
            frame=std::min(4,int(raiseAge/.03f));
        if (defense==Defense::Return) {
            // Match the portal clock even while the shared hit effect slows hero time.
            constexpr float lowerAt=ReturnTime-.12f;
            float finishRaise=std::max(0.f,.12f-raiseAge);
            if (defenseTime<finishRaise) frame=std::min(3,int((raiseAge+defenseTime)/.03f));
            else if (defenseTime<lowerAt) frame=4+std::min(7,int(8*(defenseTime-finishRaise)/(lowerAt-finishRaise)));
            else frame=3-std::min(3,int(4*(defenseTime-lowerAt)/(ReturnTime-lowerAt)));
        }
        if (defense==Defense::Recover) frame=3-std::min(3,int(defenseTime/MissRecovery*4));
        // Columns follow the normal stride. Rows 0-3 raise/lower the arms, row 4 holds.
        if (flying) flightGuard.draw(frame,p.facing,sprite);
        else if (!terrain().onGround(p)) airGuardArt.draw(frame,p.facing,sprite);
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
        blink.start=haveMotion?lastMotion.position.x:terrain().reach(p.position,p.position.x-320*p.facing*dt);
        blink.y=haveMotion?lastMotion.position.y:p.position.y;
        const bool stood=haveMotion?lastMotion.grounded:terrain().onGround(p);
        if (p.verticalSpeed<0 && stood) blink.y=p.position.y;
        blink.airborne=!stood || p.verticalSpeed<0;
        blink.end=terrain().reach({blink.start,blink.y},blink.start+blink.dir*BlinkDistance);
        float inset=std::min(18.f,std::abs(blink.end-blink.start)*.2f);
        blink.entry=blink.start+blink.dir*inset;
        blink.exit=blink.end-blink.dir*inset;
        blink.time=0;
        spellSound("portal");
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
            frame=blink.dir>0?circle:8-circle; // Preserve screen-space counterclockwise rotation after mirroring.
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
            p.position.x=terrain().reach(from,from.x+dx*step);
        p.verticalSpeed=0;
        const float bottom=standHeight(from)-FlightClearance;
        if (from.y>bottom) p.position.y=std::max(bottom,from.y-step);
        else p.position.y=std::max(terrain().flightTop(),std::min(bottom,from.y+dy*step));
        if (dt>0) gliding=p.position.x!=from.x;
    }

    float eyeAge=-1;
    void advanceEye(Player& p,std::vector<Enemy>& enemies,float dt) {
        float previous=eyeAge;
        eyeAge+=dt;
        if(previous<EyeOpen && eyeAge>=EyeOpen) {
            p.timeStop={StopDuration,drawStoppedWorld,drawSpirit,p.position.x,timeSound};
            spellSound("stop",.62f);
            p.skills[Ultimate].start(EyeCooldown);
            for(size_t i=0;i<enemies.size();i++)
                if(enemies[i].hp>0 && terrain().inView(i)) damage(enemies[i],EyeDamage);
        }
        if(eyeAge>=EyeCast) eyeAge=-1;
    }

    void drawEyeCast(const Player& p,Rectangle sprite) const {
        int row=flying?2:(terrain().onGround(p)?0:1);
        int pose=std::min(11,int(eyeAge*12/EyeCast));
        healArt.draw(pose,p.facing,sprite,row);
        Vector2 stone{p.position.x+p.facing*6,p.position.y-3};
        float charge=ease(eyeAge/EyeOpen), fade=ease((EyeCast-eyeAge)/.27f);
        float r=9+charge*19;
        DrawCircleV(stone,r,Fade(Pine,.20f*fade));
        DrawRing(stone,r-1,r,0,360,48,Fade(Jade,fade));
        for(int i=0;i<24;i++) {
            float a=i*PI/12-eyeAge*5;
            DrawLineEx(radial(stone,r-2,a),radial(stone,r-(i%3?4:7),a),1,Fade(Mint,fade));
            Vector2 mote=radial(stone,r+(1-charge)*(12+i%7),-a);
            DrawCircleV(mote,1,Fade(Jade,fade));
        }
        timeEye(stone,5+11*charge,fade);
        if(eyeAge>=EyeOpen) {
            float u=(eyeAge-EyeOpen)/(EyeCast-EyeOpen);
            float wave=30+680*u;
            DrawRing(stone,wave-10,wave,0,360,128,Fade(Jade,.36f*(1-u)));
            DrawRing(stone,wave-2,wave,0,360,128,Fade(Mint,1-u));
        }
    }

    float bindAge=-1, bindMiss=0;
    int bindDir=1;
    std::vector<size_t> locks;

    void beginBinding(const Player& p,const std::vector<Enemy>& enemies) {
        locks.clear();
        bindDir=p.facing;
        for(size_t i=0;i<enemies.size();i++) {
            const Enemy& e=enemies[i];
            float ahead=(e.x-p.position.x)*bindDir;
            if(e.hp>0 && e.platform==0 && ahead>=0 && ahead<=BindReach && terrain().canHit(p.position,i,BindHeight)) locks.push_back(i);
        }
        std::stable_sort(locks.begin(),locks.end(),[&](size_t a,size_t b){
            return (enemies[a].x-enemies[b].x)*bindDir<0;
        });
        if(locks.size()>5) locks.resize(5);
        bindMiss=locks.empty()?.65f:0.f;
        if(!locks.empty()) bindAge=0;
    }

    void advanceBinding(Player& p,std::vector<Enemy>& enemies,float dt) {
        float previous=bindAge;
        bindAge+=dt;
        if(previous<BindRelease && bindAge>=BindRelease) {
            bool applied=false;
            for(size_t index:locks) {
                if(index>=enemies.size()) continue;
                Enemy& e=enemies[index];
                if(e.hp<=0 || e.platform!=0) continue;
                e.effect={BindTime,e.boss?.5f:0.f,.20f,drawBinding};
                e.effect.ticksLeft=BindTicks;
                e.effect.tickDamage=BindTickDamage;
                e.effect.tickInterval=BindInterval;
                if(!e.boss) e.windup=0;
                applied=true;
            }
            if(applied) {
                p.skills[SkillR].start(BindCooldown);
                bindingTicks=BindTicks;
                spellSound("bind");
            }
        }
        if(bindAge>=BindCast) bindAge=-1;
    }

    void drawBindCast(const Player& p,Rectangle sprite) const {
        // Gather with both hands, lift, snap forward, then pull the bands taut.
        int i=std::min(15,int(bindAge*16/BindCast));
        int row=flying?2:(terrain().onGround(p)?0:1);
        if(i<3) (flying?flightGuard:row?airGuardArt:guardArt).draw(i,bindDir,sprite);
        else if(i<8) healArt.draw(i-1,bindDir,sprite,row);
        else (flying?airThird:third).draw(i-5,bindDir,sprite,flying?0:row);
        float u=bindAge/BindRelease, alpha=ease(u*4)*ease((BindCast-bindAge)/.21f);
        Vector2 palm{p.position.x+19*bindDir,p.position.y-4-9*std::sin(PI*fraction(u))};
        for(int side:{-1,1}) {
            Vector2 start{palm.x-bindDir*(9+12*ease(u)),palm.y+side*15};
            lightning(start,palm,unsigned(bindAge*20)*37+side,alpha,terrain().floorBelow(p.position));
        }
        crimsonSeal(palm,(8+6*ease(u))*alpha,u*2.8f,alpha,false);
        for(int j=0;j<16;j++) {
            Vector2 pos=radial(palm,11+std::fmod(j*7.3f+u*13,13.f),j*2.4f+u);
            DrawCircleV(pos,.8f,Fade(j%2?SealGold:Crimson,alpha));
        }
    }

    void releaseHeal(Player& p) {
        spellSound("heal",.39f);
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
        const float ground = standHeight(lastMotion.position);
        if (lastMotion.grounded) {
            if (p.verticalSpeed < 0) terrain().cancelJump(p); // No jumping out of a cast
        } else if (IsKeyDown(KEY_S)) {
            // Ignore fast-fall input; an airborne cast still follows normal gravity.
            p.verticalSpeed = lastMotion.verticalSpeed + 510.f*dt;
            p.position.y = std::max(12.f, std::min(ground,lastMotion.position.y + p.verticalSpeed*dt));
            if (p.position.y >= ground) p.verticalSpeed = 0;
        }
    }

    Vector2 origin(const Player& p) const {
        const float x[] = {17,18,8}, y[] = {0,-3,0};
        return {p.position.x+castDir*std::min(x[stage],terrain().edgeDistance(p.position,castDir)), p.position.y+y[stage]};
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
        if(stage==2) spellSound("beam");
        else spellSound("bolt",.37f,stage==0?1.f:1.18f);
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
            float travel = std::min(m.remaining,std::min(MissileSpeed*dt,terrain().edgeDistance(m.tip,m.dir)));
            float end = m.tip.x+m.dir*travel;
            Enemy* nearest = nullptr;
            float best = std::numeric_limits<float>::max();
            for (size_t i=0;i<enemies.size();i++) {
                Enemy& e = enemies[i];
                if (!touches(e,i,m.sweepFrom,end,m.tip.y,2)) continue;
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
            if (terrain().edgeDistance(m.tip,m.dir)<.01f) m.remaining=0;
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
        float end=at.x+castDir*std::min(BeamRange,terrain().edgeDistance(at,castDir));
        beam.struck.resize(enemies.size(),false);
        for (size_t i=0;i<enemies.size();i++) {
            if (beam.struck[i] || !touches(enemies[i],i,p.position.x,end,at.y,3)) continue;
            beam.struck[i]=true;
            damage(enemies[i],Casts[2].damage);
            burst({enemies[i].x,at.y},castDir,16,85);
        }
        beam.visualAge=.12f-beam.time;
        beam.time=std::max(0.f,beam.time-dt);
    }

    void recordDamage(const Player& p,float dt,bool hit) {
        hurtAge+=dt;
        if (hit) hurtAge=0;
        if (!flying) return;
        for (FlightHit& h:flightHits) h.age+=dt;
        flightHits.erase(std::remove_if(flightHits.begin(),flightHits.end(),
            [](FlightHit h){return h.age>KnockWindow;}),flightHits.end());
        if (!hit || previousHP<=p.hp) return;
        flightHits.push_back({0,previousHP-p.hp});
        int total=0;
        for (const FlightHit& h:flightHits) total+=h.damage;
        if (total<KnockDamage) return;
        flying=gliding=walking=false;
        spellSound("land",.38f,.78f);
        flightHits.clear();
        fallAge=0;
        fallDuration=std::sqrt(2*std::max(0.f,standHeight(lastMotion.position)-lastMotion.position.y)/510.f);
        setDefense(Defense::Idle);
    }

    void fallUncontrolled(Player& p,float dt) {
        // movePlayer runs first, so discard input and undo only costs paid this tick.
        if (p.parryTime>0) p.stamina+=12;
        if (p.dodging()) { p.stamina+=22; p.dash=Cooldown{}; }
        if (p.blocking || p.dodging()) p.stamina+=16*dt;
        p.stamina=std::min(100.f,p.stamina);
        p.blocking=p.attackQueued=p.attackPressed=false;
        p.guardTime=p.parryTime=p.dashTime=0;
        p.position=lastMotion.position;
        p.facing=lastMotion.facing;
        p.verticalSpeed=(fallAge==0?0:lastMotion.verticalSpeed)+510*dt;
        p.position.y+=p.verticalSpeed*dt;
        fallAge+=dt;
        const float ground=standHeight(lastMotion.position);
        if (p.position.y>=ground || terrain().caughtOnEdge()) {
            p.position.y=std::min(p.position.y,ground);
            p.verticalSpeed=0;
            fallAge=-1;
            hurtAge=HurtDuration;
        }
    }

    float deathHeight(float time) const {
        float t=fraction(time/1.05f);
        return deathY+(restY-deathY)*t*t;
    }
    float ashStart() const { return airDeath?.14f:Collapse.back().start+.15f; }
    float ashDuration() const { return airDeath?.87f:1.05f; }

    void drawReaction(int frame,int row,int facing,Rectangle sprite) const {
        hurtArt.draw(frame,facing,sprite,row);
        float flash=1-ease((impactAge-.035f)/.055f);
        flash+=.55f*(1-ease(std::abs(impactAge-.125f)/.035f));
        if (flash>0)
            DrawTexturePro(flashMask,{frame*256.f,row*256.f,facing*256.f,256},sprite,{0,0},0,Fade(WHITE,flash));
    }

    void drawImpactSparks() const {
        if (impactAge>=.34f) return;
        for (int i=0;i<27;i++) {
            float t=impactAge/(.18f+.04f*(i%5));
            if (t>=1) continue;
            float angle=2.4f*i, reach=12+(i*17)%27;
            float r=reach*t*(2-t);
            Vector2 tip=radial(hitPoint,r,angle);
            tip.y+=12*t*t;
            Color c=i%3==0?WHITE:(i%3==1?Color{255,174,79,255}:Color{242,47,45,255});
            DrawLineEx(tip,radial(tip,-(3+i%7)*(1-t),angle),1.2f+i%2,Fade(c,1-t*t));
        }
    }

    void drawDeath(const Player& p,Rectangle sprite) const {
        float time=p.deadTime-ashStart();
        int pose=0;
        float centerX=p.position.x;
        if (!airDeath) {
            while (pose+1<int(Collapse.size()) && p.deadTime>=Collapse[pose+1].start) ++pose;
            float room=std::max(0.f,terrain().edgeDistance(p.position,p.facing)-64*Scale);
            float shift=p.facing*std::min(room,Collapse[pose].forward*Scale);
            centerX+=shift;
            sprite.x+=shift;
        }
        if (time<0) {
            if (airDeath) drawReaction(std::min(3,int(p.deadTime*28)),3,p.facing,sprite);
            else drawReaction(pose%8,4+pose/8,p.facing,sprite);
            return;
        }
        float greyTime=airDeath?0.f:.34f;
        if (time>greyTime+ashDuration()+1.25f) return;
        for (const Flake& f:ashes[airDeath]) {
            float release=f.detach*ashDuration(),age=time-release-greyTime;
            float x=centerX+p.facing*f.offset.x;
            float y=deathHeight(ashStart()+std::min(release,time))+f.offset.y;
            float size=2*Scale;
            // Hold the grounded silhouette in place as its colours drain away.
            unsigned char shade=(3*f.color.r+6*f.color.g+f.color.b)/10;
            Color color=ColorLerp(f.color,{shade,shade,shade,255},ease(time/(airDeath?.23f:.34f)));
            if (age>-.1f) {
                float t=std::max(0.f,age);
                float life=t/(.55f+.7f*f.seed);
                if (life>=1) continue;
                float phase=f.seed*2*PI;
                x+=t*(30+52*f.seed+15*std::sin(phase+t*7));
                y-=t*(20+42*f.seed+16*std::cos(phase+t*9))+12*t*t;
                unsigned char grey=static_cast<unsigned char>(35+f.seed*96);
                color=ColorLerp(color,{grey,grey,(unsigned char)(grey+6),255},ease((age+.1f)/.2f));
                color=Fade(color,1-ease((life-.45f)/.55f));
                size*=1+.65f*std::sin(life*PI);
            }
            DrawRectangleRec({x-size/2,y-size/2,size,size},color);
        }
    }

public:
    bool customCombatSounds() const override { return true; }
    Image skillIcon(int slot) const override { return icons[slot+1]; }
    SorcererSupreme() {
        const char* names[]={"portal","flight","heal","binding","eye"};
        for(size_t i=0;i<icons.size();i++) {
            auto path=std::string(GetApplicationDirectory())+"resources/sorcerer_supreme/icons/"+names[i]+".png";
            icons[i]=LoadImage(path.c_str());
        }
        Image poses=LoadImageFromTexture(hurtArt.texture);
        ashes[0]=ashMask(poses,false);
        ashes[1]=ashMask(poses,true);
        ImageFormat(&poses,PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        auto pixels=static_cast<Color*>(poses.data);
        for (int i=0;pixels && i<poses.width*poses.height;i++) pixels[i].r=pixels[i].g=pixels[i].b=255;
        flashMask=LoadTextureFromImage(poses);
        UnloadImage(poses);
        Image edges=GenImageColor(320,180,BLANK);
        for (int y=0;y<180;y++) for (int x=0;x<320;x++) {
            float u=std::abs(x-159.5f)/160, v=std::abs(y-89.5f)/90;
            float strength=1-(1-std::pow(u,6.f))*(1-std::pow(v,6.f));
            ImageDrawPixel(&edges,x,y,Fade({215,4,26,255},strength));
        }
        vignette=LoadTextureFromImage(edges);
        SetTextureFilter(vignette,TEXTURE_FILTER_BILINEAR);
        UnloadImage(edges);
    }
    ~SorcererSupreme() override {
        for(Image icon:icons) if(icon.data) UnloadImage(icon);
        UnloadTexture(flashMask);
        UnloadTexture(vignette);
    }
    float onHurt(Vector2 contact) override {
        hitPoint=contact;
        impactAge=0;
        return .16f;
    }
    void drawScreenEffects() const override {
        if (impactAge<.42f)
            DrawTextureEx(vignette,{0,0},0,2,Fade(WHITE,.82f*(1-ease(impactAge/.42f))));
    }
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
            spellSound("block",.36f);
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
            counter.target={source.x,terrain().enemyY(attack.source)+5};
            const Rectangle view=terrain().view();
            counter.exit={std::max(view.x+3,std::min(view.x+view.width-3,source.x-source.facing*24)),counter.target.y};
            burst(counter.entry,p.facing,9,48);
            burst(counter.exit,source.facing,7,44);
        }
        return GuardResult::Intercepted;
    }

    void updateDead(Player& p,float dt) override {
        impactAge+=dt;
        if (!dying) {
            dying=true;
            deathY=haveMotion?lastMotion.position.y:p.position.y;
            restY=terrain().caughtOnEdge()?deathY:standHeight({p.position.x,deathY});
            airDeath=deathY<restY;
        }
        p.position.y=deathHeight(p.deadTime);
        p.verticalSpeed=0;
        p.shadow=1-ease((p.deadTime-ashStart()-(airDeath?0.f:.34f))/ashDuration());
        flying=gliding=false;
        eyeAge=bindAge=healCast=pulseAge=-1;
        advanceClosing(dt);
    }

    void update(Player& p,std::vector<Enemy>& enemies,float dt) override {
        // One discharge per pulse regardless of how many enemies are bound.
        if(bindingTicks>0) {
            int ticks=0;
            for(const Enemy& e:enemies)
                if(e.hp>0 && e.effect.draw==drawBinding) ticks=std::max(ticks,e.effect.ticksLeft);
            if(ticks<bindingTicks) {
                if(ticks) spellSound("shock",.19f,1.f+ticks*.035f);
                else spellSound("break",.32f);
                bindingTicks=ticks;
            }
        }
        // In a level, walls and conveyor belts also move the player between two updates.
        if (haveMotion) lastMotion.position={terrain().previousX(lastMotion.position.x),terrain().previousY(lastMotion.position.y)};
        impactAge+=dt;
        idleTime=std::fmod(idleTime+dt,2.f);
        bindMiss=std::max(0.f,bindMiss-dt);
        bool hit=seenHits>=0 && p.hurtHits!=seenHits;
        recordDamage(p,dt,hit);
        if (hit) {
            // Hurt: cancel the cast, but the combo can go on after the stagger.
            eyeAge=bindAge=healCast=-1;
            if (stage >= 0) comboTime = ComboWindow;
            stage = -1;
            buffered = 0;
            beam.time = 0;
        }
        seenHits = p.hurtHits;
        if (fallAge>=0) {
            fallUncontrolled(p,dt);
            lastMotion={p.position,p.verticalSpeed,p.facing,false,terrain().onGround(p)};
            previousHP=p.hp;
            advanceClosing(dt);
            advanceEffects(p,enemies,dt);
            return;
        }
        updateDefense(p,enemies,dt);
        if (IsKeyPressed(KEY_Q) && !p.staggered() && p.skills[SkillQ].ready()) {
            flying=!flying;
            spellSound(flying?"lift":"land",.4f);
            flightHits.clear();
            gliding=false;
            p.skills[SkillQ].readyAge=0; // Flash the slot on each toggle, without a cooldown.
        }
        const bool guarding=defense!=Defense::Idle;
        if (guarding || blink.active() || p.dodging() || p.staggered()) eyeAge=bindAge=healCast=-1;
        else if (stage<0 && healCast<0 && bindAge<0 && eyeAge<0) {
            if (IsKeyPressed(KEY_F) && p.skills[Ultimate].ready() && p.timeStop.remaining<=0) {
                eyeAge=0;
                spellSound("charge",.41f);
            }
            else if (IsKeyPressed(KEY_E) && p.skills[SkillE].ready()) healCast=0;
            else if (IsKeyPressed(KEY_R) && p.skills[SkillR].ready()) beginBinding(p,enemies);
        }
        const bool skillCast=healCast>=0 || bindAge>=0 || eyeAge>=0;
        const bool clicked = p.attackPressed && !guarding && !skillCast;
        const bool continuingDodge = p.dodging() && (lastMotion.dodging || !IsKeyPressed(KEY_LEFT_SHIFT));
        const bool casting = !guarding && !blink.active() && !p.blocking && !continuingDodge && (stage>=0 || clicked || skillCast);
        if (casting) holdCastPosition(p,dt);
        advanceClosing(dt);
        if (!casting && p.dashTime>DashHold && IsKeyPressed(KEY_LEFT_SHIFT)) {
            if (blink.active()) p.stamina=std::min(100.f,p.stamina+22.f);
            else beginBlink(p,dt);
        }
        bool blinking=blink.active();
        if (blinking) advanceBlink(p,dt);
        else if (flying && defense!=Defense::Return) updateFlight(p,dt);
        if (eyeAge>=0) advanceEye(p,enemies,dt);
        if (bindAge>=0) advanceBinding(p,enemies,dt);
        if (healCast>=0) {
            float previous=healCast;
            healCast+=dt;
            if (previous<HealRelease && healCast>=HealRelease) releaseHeal(p);
            if (healCast>=HealDuration) healCast=-1;
        }
        // Stop stepping at the arena edges and keep the current foot planted during hit stop.
        if (dt>0) {
            walking=!flying && !blinking && !casting && !p.dodging() && !p.staggered() && terrain().onGround(p)
                && (IsKeyDown(KEY_D)!=IsKeyDown(KEY_A)) && (!haveMotion || p.position.x!=lastMotion.position.x);
            // Keep the same stride phase when raising the shield mid-step.
            walkTime=walking?std::fmod(walkTime+dt/(p.blocking?.68f:.50f),1.f):0;
        }
        lastMotion = {p.position,p.verticalSpeed,p.facing,p.dodging(),terrain().onGround(p)};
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
        previousHP=p.hp;
        advanceEffects(p,enemies,dt);
    }

    void advanceEffects(const Player& p,std::vector<Enemy>& enemies,float dt) {
        if (dt<=0) return;
        if (pulseAge>=0) {
            pulseAge+=dt;
            if (pulseAge>=1.1f) pulseAge=-1;
        }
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
        if (p.hp<=0) {
            if (dying) drawDeath(p,sprite);
            else drawReaction(0,terrain().onGround(p)?4:3,p.facing,sprite);
            drawImpactSparks();
            return;
        }
        drawHealingField(p);
        if(bindMiss>0) {
            const Rectangle view=terrain().view();
            int x=int(std::max(view.x+2,std::min(view.x+view.width-62,p.position.x-30)));
            int y=int(p.position.y-43);
            DrawText("NO TARGET",x+1,y+1,10,Fade(Wine,ease(bindMiss/.2f)));
            DrawText("NO TARGET",x,y,10,Fade(Glint,ease(bindMiss/.2f)));
        }
        drawPortals(closing);
        drawPortals(blink);
        if (impactAge==0)
            drawReaction(0,flying?2:(terrain().onGround(p)?0:1),p.facing,sprite);
        else if (fallAge>=0)
            drawReaction(std::min(7,int(fallAge*8/std::max(.01f,fallDuration))),3,p.facing,sprite);
        else if (blink.active()) drawBlinkSprite(sprite);
        else if (defense!=Defense::Idle && p.hp>0) drawDefense(p,sprite);
        else if (hurtAge<HurtDuration && p.staggered())
            drawReaction(std::min(7,int(hurtAge*8/HurtDuration)),flying?2:(terrain().onGround(p)?0:1),p.facing,sprite);
        else if (eyeAge>=0) drawEyeCast(p,sprite);
        else if (bindAge>=0) drawBindCast(p,sprite);
        else if (healCast>=0) {
            int row=flying?2:(terrain().onGround(p)?0:1);
            healArt.draw(std::min(11,int(healCast*12/HealDuration)),p.facing,sprite,row);
        }
        else if (stage>=0) {
            const Cast& c=Casts[stage];
            const Sheet& pose=*(flying?airCasts:casts)[stage];
            // Extra columns animate recovery without delaying firing or the next cast.
            const float recoveryStart=c.frames*c.frameTime;
            int index=castTime<recoveryStart ? int(castTime/c.frameTime)
                : c.frames+int((pose.frames-c.frames)*fraction((castTime-recoveryStart)/c.recovery));
            pose.draw(std::min(index,pose.frames-1),castDir,sprite,!flying && !terrain().onGround(p)?1:0);
            Vector2 at=origin(p);
            if (!released || beam.time>0) {
                float charge=std::min(1.f,castTime/(c.frameTime*c.releaseFrame));
                float size=(stage==2?25.f:14.f)*(.35f+.65f*charge);
                sealArt.draw(int(castTime*42)%8,castDir,{at.x-size/2,at.y-size/2,size,size});
            }
            if (beam.time>0) {
                float length=std::min(BeamRange,terrain().edgeDistance(at,castDir));
                float height=19*std::min(1.f,beam.time/.035f);
                beamArt.draw(std::min(beamArt.frames-1,int(beam.visualAge*beamArt.frames/.12f)),castDir,
                    {castDir>0?at.x:at.x-length,at.y-height/2,length,height});
            }
        } else if (lowerRemaining>0 && !p.staggered()) drawDefense(p,sprite);
        else if (flying) {
            const Sheet& pose=gliding?glide:hover;
            sprite.y+=std::sin(idleTime*2*PI)*1.25f;
            pose.draw(int(idleTime*8)%8,p.facing,sprite);
        } else if (walking) walk.draw(walkFrame(),p.facing,sprite);
        else if (!terrain().onGround(p)) {
            // Follow the jump arc even when the player accelerates descent.
            float phase=fraction((p.verticalSpeed+222.f)/444.f);
            air.draw(std::min(air.frames-1,int(phase*air.frames)),p.facing,sprite);
        } else idle.draw(int(idleTime*8)%idle.frames,p.facing,sprite);

        drawHealingLight(p);
        drawImpactSparks();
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

