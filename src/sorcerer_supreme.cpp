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

float distanceToEdge(float x, int dir) { return std::max(0.f, dir > 0 ? WorldWidth-x : x); }
bool touches(const Enemy& e, float start, float end, float y, float radius) {
    return e.hp > 0 && y+radius >= DeckY-SkullHeight && y-radius <= DeckY
        && e.x+SkullHalfWidth >= std::min(start,end) && e.x-SkullHalfWidth <= std::max(start,end);
}
void damage(Enemy& e, int amount) { e.hp = std::max(0, e.hp-amount); }

class SorcererSupreme final : public Character {
    Sheet idle{"pixel_reference/right",1}, walk{"sorcerer_supreme_walking",6};
    Sheet first{"sorcerer_supreme_attack1",6}, second{"sorcerer_supreme_attack2",6}, third{"sorcerer_supreme_attack3",8};
    Sheet boltArt{"golden_missile",8}, beamArt{"golden_beam",8}, sealArt{"casting_seal",8};
    std::array<const Sheet*,3> casts{{&first,&second,&third}};
    std::vector<Missile> missiles;
    std::vector<Ember> embers;
    Beam beam;
    int stage = -1, nextStage = 0, buffered = 0, castDir = 1;
    int seenHits = -1;  // Last Player::hurtHits; -1 = not read yet
    float castTime = 0, comboTime = 0, walkTime = 0;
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
    void update(Player& p,std::vector<Enemy>& enemies,float dt) override {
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
        const bool casting = !p.blocking && !continuingDodge && (stage>=0 || clicked);
        if (casting) holdCastPosition(p,dt);
        lastMotion = {p.position,p.verticalSpeed,p.facing,p.dodging()};
        haveMotion = true;
        walking=!casting && !p.dodging() && !p.staggered() && p.position.y>=DeckY-GroundOffset-.1f && (IsKeyDown(KEY_D)!=IsKeyDown(KEY_A));
        walkTime=walking?std::fmod(walkTime+dt,.6f):0;
        if (p.blocking || p.dodging()) {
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
        if (stage>=0) {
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
        else idle.draw(0,p.facing,sprite);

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

