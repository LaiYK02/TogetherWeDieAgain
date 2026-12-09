#include "character.h"
#include <array>
#include <cmath>
#include <limits>
#include <string>

namespace {
constexpr float Scale = 0.375f, FootRow = 192, GroundOffset = 22;
constexpr float DeckY = 264, WorldWidth = 640, SkullHeight = 32, SkullHalfWidth = 9;
constexpr float ComboWindow = 0.65f, MissileSpeed = 300, MissileRange = 196, BeamRange = 326;

struct Cast {
    int frames, releaseFrame, damage;
    float frameTime, recovery;
};
constexpr Cast Casts[] = {{6, 2, 15, .045f, .070f}, {6, 2, 17, .045f, .075f},
                          {8, 3, 32, .046f, .125f}};

struct Sheet {
    Texture2D texture{};
    int frames;
    Sheet(const char* name, int count) : frames(count) {
        std::string path = std::string(GetApplicationDirectory()) + "resources/sorcerer_supreme/" + name + ".png";
        texture = LoadTexture(path.c_str());
        if (texture.id) SetTextureFilter(texture, TEXTURE_FILTER_POINT);
    }
    Sheet(const Sheet&) = delete;
    Sheet& operator=(const Sheet&) = delete;
    ~Sheet() { if (texture.id) UnloadTexture(texture); }
    void draw(int frame, int facing, Rectangle dest, Color tint = WHITE) const {
        float width = float(texture.width / frames);
        DrawTexturePro(texture, {frame*width, 0, facing*width, float(texture.height)}, dest, {0,0}, 0, tint);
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

class SorcererSupreme final : public Character {
    Sheet idle{"sorcerer_supreme_idle",8}, air{"sorcerer_supreme_air",8}, walk{"sorcerer_supreme_walking",6};
    Sheet first{"sorcerer_supreme_attack1",6}, second{"sorcerer_supreme_attack2",6}, third{"sorcerer_supreme_attack3",8};
    Sheet boltArt{"golden_missile",8}, beamArt{"golden_beam",8}, sealArt{"casting_seal",8};
    Sheet dashArt{"sorcerer_supreme_dash",16}, airDashArt{"sorcerer_supreme_air_dash",16}, portalArt{"blink_portal",16};
    Blink blink, closing;
    std::array<const Sheet*,3> casts{{&first,&second,&third}};
    std::vector<Missile> missiles;
    std::vector<Ember> embers;
    Beam beam;
    int stage = -1, nextStage = 0, buffered = 0, castDir = 1;
    int seenHits = -1;  // Last Player::hurtHits; -1 = not read yet
    float castTime = 0, comboTime = 0, walkTime = 0, idleTime = 0;
    bool released = false, walking = false;
    // Shared movement runs first. Keep only the last movement state, so damage,
    // parries and other changes to Player survive a cast.
    struct Motion {
        Vector2 position;
        float verticalSpeed;
        int facing;
        bool dodging;
    } lastMotion{};
    bool haveMotion = false;

    void advanceClosing(float dt) {
        if (!closing.active()) return;
        closing.time+=dt;
        if (closing.time>=BlinkTime+CloseTime) closing.time=-1;
    }

    void beginBlink(const Player& p,float dt) {
        blink.dir=p.facing;
        blink.start=haveMotion?lastMotion.position.x:std::max(17.f,std::min(623.f,p.position.x-320*p.facing*dt));
        blink.y=haveMotion?lastMotion.position.y:p.position.y;
        if (p.verticalSpeed<0 && blink.y>=DeckY-GroundOffset) blink.y=p.position.y;
        blink.airborne=blink.y<DeckY-GroundOffset || p.verticalSpeed<0;
        blink.end=std::max(17.f,std::min(623.f,blink.start+blink.dir*BlinkDistance));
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
        const Sheet& pose=blink.airborne?airDashArt:dashArt;
        DrawTexturePro(pose.texture,src,dst,{0,0},0,WHITE);
    }

    void holdCastPosition(Player& p, float dt) const {
        if (p.dodging()) {
            // Shared movement just accepted Shift. Undo its cost and restore the
            // normal stamina regeneration skipped on that frame.
            p.dashTime = 0;
            p.stamina = std::min(100.f, p.stamina + 22.f + 16.f*dt);
        }
        if (!haveMotion) return; // First update after a hero switch uses the incoming position.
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
    void updateDead(Player&,float dt) override { advanceClosing(dt); }

    void update(Player& p,std::vector<Enemy>& enemies,float dt) override {
        idleTime=std::fmod(idleTime+dt,1.f);
        if (seenHits >= 0 && p.hurtHits != seenHits) {
            // Hurt: cancel the cast, but the combo can go on after the stagger.
            if (stage >= 0) comboTime = ComboWindow;
            stage = -1;
            buffered = 0;
            beam.time = 0;
        }
        seenHits = p.hurtHits;
        const bool clicked = p.attackPressed;
        const bool continuingDodge = p.dodging() && (lastMotion.dodging || !IsKeyPressed(KEY_LEFT_SHIFT));
        const bool casting = !blink.active() && !p.blocking && !continuingDodge && (stage>=0 || clicked);
        if (casting) holdCastPosition(p,dt);
        advanceClosing(dt);
        if (!casting && p.dashTime>DashHold && IsKeyPressed(KEY_LEFT_SHIFT)) {
            if (blink.active()) p.stamina=std::min(100.f,p.stamina+22.f);
            else beginBlink(p,dt);
        }
        bool blinking=blink.active();
        if (blinking) advanceBlink(p,dt);
        lastMotion = {p.position,p.verticalSpeed,p.facing,p.dodging()};
        haveMotion = true;
        walking=!blinking && !casting && !p.dodging() && !p.staggered() && p.position.y>=DeckY-GroundOffset-.1f && (IsKeyDown(KEY_D)!=IsKeyDown(KEY_A));
        walkTime=walking?std::fmod(walkTime+dt,.6f):0;
        if (p.blocking || blinking || p.dodging()) {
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
        drawPortals(closing);
        drawPortals(blink);
        if (blink.active()) drawBlinkSprite(sprite);
        else if (stage>=0) {
            const Cast& c=Casts[stage];
            casts[stage]->draw(std::min(c.frames-1,int(castTime/c.frameTime)),castDir,sprite);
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
        } else if (walking) walk.draw(int(walkTime*10)%6,p.facing,sprite);
        else {
            const Sheet& pose=p.position.y<DeckY-GroundOffset?air:idle;
            pose.draw(int(idleTime*8)%8,p.facing,sprite);
        }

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

