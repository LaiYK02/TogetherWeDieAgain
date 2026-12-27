/*******************************************************************************************
*   TOGETHER WE DIE AGAIN - TEAM NOTES (please read before you change anything)
*
*   1. WHERE DOES MY CODE GO?
*      Ask: "Is this for EVERY hero, or only for MINE?"
*        Every hero -> main.cpp               e.g. walking, jump, block, stagger, enemies, map, HUD,
*                                                  hit stop, screen shake, damage numbers
*        Only mine  -> src/<your_hero>.cpp    e.g. combo, Q/E/R/F skills, special dash,
*                                                  sprites, damage and range of your attacks
*      Never write "if the hero is X" in main.cpp. Put that in X's own file.
*
*   2. ADD A NEW HERO
*      a. Create src/<your_hero>.cpp (directly in src/, subfolders are NOT compiled).
*      b. Put your pictures in resources/<your_hero>/.
*      c. Write a class from Character with update() and draw(), inside namespace { }.
*         Shortest example: sorcerer_supreme.cpp. With sprites and combo: enjin.cpp.
*      d. Register it at the bottom:  RegisterCharacter<MyHero> registration("my_hero");
*      e. In main.cpp, put the same id in a nullptr slot of heroSlots[] (keys 1-4),
*         and add a card for it in cards[] of hero_select.cpp (the select screen, raygui).
*         1 = enjin, 2 = sorcerer_supreme, 3 = elf_archer, 4 = wargreymon
*
*   3. RULES FOR YOUR HERO FILE
*      - Use the dt given to update() for all timers and movement, NOT GetFrameTime().
*        dt is 0 during hit stop, so never divide by dt.
*        dt is smaller during your own perfect block, so your hero slows down by itself.
*      - update() runs every frame after movePlayer(), but not while the player is dead.
*        Then updateDead() runs instead: write your death animation there.
*        To change the normal movement, edit Player& p inside your own update().
*      - To hurt an enemy just lower e.hp (not below 0). Freeze, shake, flash, knockback and
*        damage number then happen by themselves. Hit each enemy once per attack.
*      - Being hurt staggers every hero (StaggerTime). main.cpp already stops walking, jumping
*        and clicking. In your file: read LMB with p.attackPressed (not IsMouseButtonPressed),
*        do not start Q/E/R/F skills while p.staggered(), and when p.hurtHits goes up, cancel
*        your attack but keep the combo, and play your hurt animation.
*      - Switching hero or pressing T deletes your object and makes a new one. Load textures
*        in the constructor and unload them in the destructor, never in draw().
*        HP, MP and stamina live in Player and are shared by all heroes.
*      - Load files with GetApplicationDirectory() + "resources/...".
*
*   4. SIZES
*      Game positions use a 640x360 grid, drawn 3x larger at 1920x1080 (RenderScale).
*      Use 640x360 numbers everywhere. Lines: use DrawLineEx, DrawLine is too thin.
*
*   5. KEYS ALREADY USED BY EVERYONE
*      A D move | W/Space jump | S fall faster | Left Shift dash (cannot be hit) | RMB tap: perfect block, hold: block
*      1-4 switch hero | T reset | Esc quit
*      Free for your hero: LMB (attack), Q E R (skills) and F (ultimate)
*      Skill bar: when a skill is used, call p.skills[SkillQ].start(seconds) (SkillE, SkillR, Ultimate).
*      main.cpp counts it down and draws the bar; check p.skills[...].ready() before using a skill.
*      The Shift slot shows p.dash. If your dash lasts longer than 0.14 s, call p.dash.start(length).
*
*   6. LEVEL EDITOR
*      Open it from the hero select screen or with: main.exe --editor
*      Levels are saved in levels/, tile sets are in resources/tilesets/. Code: level.cpp (files,
*      collision, tile physics), level_editor.cpp (screen), play_test.cpp (playing). MY LEVELS on the hero select
*      screen (level_select.cpp) plays them without the editor.
*      A hero works in levels when it asks terrain() (terrain.h) for the ground, walls and enemy heights
*      instead of using fixed numbers; then add its id to levelHeroes in hero_play.cpp. All four heroes do.
*      Characters without code: 6x6 sprite sheet + properties in resources/characters/. Code:
*      sprite_character.cpp (files, drawing), character_screen.cpp (screen).
*      Enemies and NPCs of a level: units.cpp. They copy the numbers of the enemies below.
*
*   7. TEAMWORK
*      - Do not edit another member's hero file without asking.
*      - main.cpp and character.h affect everyone: tell the team first, keep changes small.
*      - Pull before you start. Build and try ALL heroes (keys 1-4) before you push.
*      - Do not commit .exe files (.gitignore already skips them).
********************************************************************************************/

#include "character.h"
#include "skeleton_art.h"
#include "audio.h"
#include "hero_rules.h"
#include "hero_select.h"
#include "level_editor.h"
#include "level_select.h"
#include "rlgl.h"
#include <cmath>
#include <cstring>
#include <memory>
#include <string>

#ifdef _WIN32
void disableGameWindowIme(void* window);
#endif

namespace {
// Game logic uses a 640x360 grid; everything is drawn RenderScale times larger (1920x1080).
constexpr int W = 640, H = 360, Deck = 264, RenderScale = 3;
constexpr float RestY = Deck - 22, Left = 17, Right = W - 17;
constexpr int PierLayer = 0;
constexpr float SwordSight = 155, BowSight = 218;
constexpr float RespawnTime = 2;    // A killed enemy comes back where it died after this long
float bound(float v, float lo, float hi) { return std::max(lo, std::min(v, hi)); }
Color ink(unsigned rgb) { return GetColor((rgb << 8) | 255); }
void box(int x,int y,int w,int h,unsigned c) { DrawRectangle(x,y,w,h,ink(c)); }
void stroke(int x,int y,int ex,int ey,unsigned c) { DrawLineEx({x+.5f,y+.5f},{ex+.5f,ey+.5f},1,ink(c)); }
unsigned hash(unsigned x) { x ^= x >> 16; x *= 0x7feb352du; return x ^ (x >> 15); }

void cloud(int x,int y,int size) {
    const int heights[] = {1,2,3,3,5,6,6,5,3,4,4,3,2,2,1};
    for (int i=0;i<15;i++) {
        int h = heights[i]*size;
        box(x+i*size*2,y-h,2*size,h,0xe4a8ac);
        box(x+i*size*2,y-h,2*size,std::min(h,2*size),0xffd4ae);
    }
    box(x+size*5,y+size,size*25,size,0xedbab1);
}

void headland(int start,int end,int base,int height,unsigned face,unsigned top) {
    for (int x=start;x<end;x+=3) {
        float t=float(x-start)/(end-start);
        float hill=std::sin(t*3.14159f);
        int h=2+int(hill*(height + 5*std::sin(t*13) + 4*std::sin(t*29)));
        box(x,base-h,3,h,face);
        box(x,base-h,3,2,top);
    }
}

void scenery(float time) {
    const unsigned sky[]={0x696d99,0x847aa2,0x9f85a6,0xbd91a7,0xdba1a5,0xf1b49f,0xffcaa1,0xffdbad};
    for (int i=0;i<8;i++) box(0,22*i,W,23,sky[i]);
    DrawCircle(232,138,27,ink(0xffe7af));
    box(200,147,64,2,0xffcaa1);
    cloud(62,94,2); cloud(286,79,3); cloud(472,119,2); cloud(171,120,1);
    headland(-36,167,171,22,0xa48d9c,0xb29daa);
    headland(277,542,173,29,0x968898,0xac96a0);
    headland(453,681,177,28,0x736e84,0x878095);
    // Lantern room, striped tapered masonry and the keeper's cottage.
    box(423,122,11,33,0xd9b0a1); box(430,122,4,33,0xa1838b);
    box(422,140,13,8,0xa56670); box(424,119,9,4,0x775f75);
    box(421,118,15,2,0x574f69); box(424,110,9,8,0x61596e);
    box(426,111,5,6,0xffe8aa); box(428,110,1,8,0xa87c76);
    box(422,108,13,2,0x63586c); box(425,106,7,2,0x63586c); box(428,102,1,4,0x63586c);
    box(437,145,16,10,0xc29b8e); box(435,143,19,3,0x805e70); box(438,141,13,2,0x805e70);
    const unsigned sea[]={0xa5b9b4,0x91b3b0,0x79a6a6,0x67979e,0x538594,0x44778a,0x386c80,0x315c72};
    for (int i=0;i<8;i++) box(0,174+24*i,W,24,sea[i]);
    for (int i=0;i<410;i++) {
        unsigned h=hash(i+13);
        int y=174+h%186, x=(int((h>>9)%682)+int(time*(2+(i%4))))%682-24;
        int width=2+(h>>19)%12;
        bool glint=std::abs(x-232)<(y-164)*0.41f+9;
        box(x,y,width,1,glint ? 0xffd8a0 : (y<222?0xc1c7b4:0x79a2a4));
    }
    // Two low skerries and seabirds at the waterline.
    headland(41,88,187,6,0x777887,0xa49a9a);
    for(int i=0;i<4;i++){
        int x=287+14*i,y=111+(i%3)*4;
        stroke(x-4,y-2,x,y,0x776c7f);stroke(x,y,x+3,y-2,0x776c7f);
    }
}

void mooring(int x,int y,int height) {
    box(x-4,y-height,8,height,0x503c46); box(x-3,y-height,3,height,0x9e6957);
    box(x-5,y-height,10,3,0xc39976);
    for(int i=0;i<3;i++) box(x-5,y-height+6+i*2,10,1,0xdcbb84);
}
void pier() {
    // Braced piles show through the open space below the walking surface.
    for (int x=-20;x<W;x+=77) {
        for(int k=0;k<5;k++) {
            stroke(x,281+k,x+76,329+k,0x58434a);
            stroke(x+76,281+k,x,329+k,0x664c4d);
        }
        box(x+4,278,11,82,0x533f49);box(x+5,281,3,79,0x926250);
        box(x+4,340,11,20,0x424b54);box(x+2,311,15,3,0xb48a65);
    }
    // Sagging rope rails stay behind all combat silhouettes.
    for(int x=10;x<W;x+=103){
        for(int j=0;j<103 && x+j<W-10;j++) {
            int y=245+int(8*std::sin(j*3.14159f/103));
            box(x+j,y,1,2,0x917265);box(x+j,y,1,1,0xcfab80);
        }
        mooring(x,Deck,26);
    }
    box(0,Deck,W,18,0x453846);
    const unsigned planks[]={0xb78162,0xc18e6c,0xa9745d,0xc69670};
    for(int x=0;x<W;x+=21) {
        int i=x/21;
        box(x,Deck,20,4,0xeac394);box(x,Deck+3,20,8,planks[i%4]);
        box(x+3,Deck+6,9+(i%6),1,0x9b6d5a);box(x+17,Deck+5,1,2,0x634d50);
    }
    box(0,Deck+12,W,4,0x886152);box(0,Deck+12,W,1,0xb68766);
    mooring(4,Deck,43);mooring(W-5,Deck,43);
    // Harbour pennant at the western boundary.
    box(4,193,2,40,0x5d4650);
    box(6,194,16,2,0xe4ad74);box(6,196,13,2,0xcc735b);box(6,198,9,2,0xcc735b);
}

// Hit feedback: works for every hero, triggered whenever an enemy loses HP.
constexpr float HitStopTime=0.1f;                       // The whole game freezes this long
constexpr float ShakeTime=0.2f, ShakeSize=4;            // Then the screen shakes
constexpr float FlashTime=0.12f, CorpseTime=0.35f;      // White flash; how long a killed enemy stays visible
constexpr float KnockSpeed=160, KnockDrag=10;           // Pushes an enemy about 16 pixels
constexpr float WaveTime=0.32f, NumberTime=0.8f;
struct Reaction {
    float age=10, push=0;
    float idle=0, distance=0, recovery=-1;
};
struct Wave { Vector2 pos; int dir; float age; };
struct Spark { Vector2 pos, velocity; float life, maxLife; bool dust; };
struct DamageNumber { Vector2 pos, velocity; int value; float age; };
struct Impact {
    float stop=0, shake=0;
    std::vector<Reaction> reactions;
    std::vector<Wave> waves;
    std::vector<Spark> sparks;
    std::vector<DamageNumber> numbers;
};
struct Arrow { Vector2 pos, velocity; size_t source; };
struct Arena {
    Player player;
    std::vector<Enemy> enemies{{false,416},{true,557}};
    std::vector<Arrow> arrows;
    Impact impact;
};
bool sees(const Enemy& e,const Player& p,int layer) {
    return e.platform==layer && std::abs(e.x-p.position.x)<=(e.archer?BowSight:SwordSight)
        && std::abs(p.position.y-RestY)<=50;
}
// Keys 1-4 pick these heroes. Same order as the cards on the hero select screen (hero_select.cpp).
const char* const heroSlots[]={"enjin","sorcerer_supreme","elf_archer","wargreymon"};
CharacterFactory findHero(const char* id) {
    if(id) for(const auto& entry:characters())
        if(std::strcmp(id,entry.id)==0) return entry.create;
    return nullptr;
}
// Perfect block: tap RMB just before a hit lands. The slow motion belongs to that player and
// everyone can see it; the shake and zoom are only in the local player's camera (viewCamera).
constexpr float ParryWindow=0.2f, ParryCost=12;         // How long after the click a hit counts
constexpr float PerfectTime=0.6f, PerfectSlow=0.25f;    // Player's speed during a perfect block
constexpr float PerfectEaseIn=0.08f, PerfectEaseOut=0.25f;
constexpr float PerfectZoom=0.35f, PerfectShake=5, PerfectShakeTime=0.25f;
// Death close-up: only in the camera of the player who died
constexpr float DeathZoom=1, DeathZoomTime=1, DeathViewUp=20;   // Aims a little above the body
// 1 during a perfect block, easing back to 0 at its end
float perfectAmount(const Player& p) {
    float t=bound(p.perfectTime/PerfectEaseOut,0,1);
    return t*t*(3-2*t);
}
// Being hurt: the player cannot walk, jump or attack for a moment. Dash or block to escape.
constexpr float StaggerTime=0.22f;
void hurt(Player& p,int damage,bool standardGuard=true) {
    if(p.hp<=0 || p.dodging() || p.perfectTime>0) return;
    if(standardGuard && p.parryTime>0) { p.parryTime=0; p.perfectTime=PerfectTime; return; }
    if(p.invulnerable>0) return;
    if(standardGuard && p.blocking && p.stamina>=10) { p.stamina-=10; p.blockedHits++; return; }
    p.hp=std::max(0,p.hp-damage);
    p.invulnerable=0.42f;   // Longer than StaggerTime, so nobody is hit again before they can act
    p.staggerTime=StaggerTime;
    p.hurtHits++;
}
void fall(Player& p,float dt,float gravity=510,float maxFallSpeed=0) {
    p.verticalSpeed+=gravity*dt;
    if(maxFallSpeed>0) p.verticalSpeed=std::min(p.verticalSpeed,maxFallSpeed);
    p.position.y=bound(p.position.y+p.verticalSpeed*dt,12,RestY);
    if(p.position.y>=RestY) p.verticalSpeed=0;
}
void movePlayer(Player& p,float dt,const MovementSettings& movement) {
    int direction=int(IsKeyDown(KEY_D))-int(IsKeyDown(KEY_A));
    bool wasDashing=p.dashTime>0;
    const bool air=movement.directionalAirDash && p.position.y<RestY;
    const bool freeAir=air && p.skills[Ultimate].left>0;
    if(!air) p.airDashUsed=false;
    if(!wasDashing) p.airDashDir={};
    p.airDashStarted=false;
    p.staggerTime=std::max(0.f,p.staggerTime-dt);
    if(IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) p.guardTime+=dt;
    if(IsMouseButtonReleased(MOUSE_BUTTON_RIGHT)) p.guardTime=0;
    p.parryTime=std::max(0.f,p.parryTime-dt);
    if(IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) && p.stamina>=ParryCost) {
        p.parryTime=ParryWindow; p.stamina-=ParryCost;
    }
    p.blocking=IsMouseButtonDown(MOUSE_BUTTON_RIGHT) && p.guardTime>=GuardHoldTime && p.stamina>=10;
    if(IsKeyPressed(KEY_LEFT_SHIFT) && (freeAir || ((!air || !p.airDashUsed) && p.stamina>=movement.dashCost))
        && (!movement.dashHasCooldown || p.dash.ready())) {
        if(!freeAir) p.stamina-=movement.dashCost;
        p.dashTime=movement.dashDuration;
        if(movement.dashHasCooldown) p.dash.start(movement.dashDuration);
        else if(direction) p.facing=direction;
        p.dashCanExtend=movement.heldDashDuration>movement.dashDuration;
        if(!direction && movement.idleDashFacing) p.facing=movement.idleDashFacing;
        p.airDashDir={};
        if(air) {
            const int vertical=int(IsKeyDown(KEY_S))-int(IsKeyDown(KEY_W));
            const float scale=direction && vertical ? .70710678f : 1.f;
            p.airDashDir={scale*(direction || vertical ? direction : p.facing),scale*vertical};
            p.airDashUsed=p.airDashStarted=true;
            p.verticalSpeed=0;
        }
    }
    if(p.dashCanExtend) {
        p.dashCanExtend=p.dodging() && IsKeyDown(KEY_LEFT_SHIFT);
        if(p.dashCanExtend && p.dashTime<=dt) {
            p.dashTime+=movement.heldDashDuration-movement.dashDuration;
            if(movement.dashHasCooldown) {
                p.dash.total=movement.heldDashDuration;
                p.dash.left=p.dashTime;
            }
            p.dashCanExtend=false;
        }
    }
    if(p.blocking || p.parryTime>0 || p.dashTime>0) { p.staggerTime=0; p.attackQueued=false; }
    // A click during the stagger is remembered until it ends
    p.attackPressed=IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || p.attackQueued;
    p.attackQueued=p.staggered() && p.attackPressed;
    if(p.staggered()) { direction=0; p.attackPressed=false; }
    if(!wasDashing && direction) p.facing=direction;
    if(p.airDashing()) {
        // W/S steer the launch instead of queuing a jump or fast fall.
        p.jumpBuffer=0;
        float distance=movement.dashSpeed*std::min(dt,p.dashTime);
        p.position.x=bound(p.position.x+p.airDashDir.x*distance,Left,Right);
        p.position.y=bound(p.position.y+p.airDashDir.y*distance,12,RestY);
        p.dashTime=std::max(0.f,p.dashTime-dt);
        p.invulnerable=std::max(0.f,p.invulnerable-dt);
        return;
    }
    const bool jumpPressed=!p.staggered() && (IsKeyPressed(KEY_SPACE)||IsKeyPressed(KEY_W));
    p.jumpBuffer=p.staggered()?0.f:std::max(0.f,p.jumpBuffer-dt);
    if(jumpPressed) p.jumpBuffer=movement.jumpBufferTime;
    if(dt>0 || movement.jumpBufferTime<=0) {
        const bool grounded=p.position.y>=RestY;
        const float jumpSpeed=-222*movement.jumpTimeScale;
        const float gravity=(IsKeyDown(KEY_S)?1000.f:510.f)*movement.jumpTimeScale*movement.jumpTimeScale;
        if(grounded && (jumpPressed || p.jumpBuffer>0)) {
            p.verticalSpeed=jumpSpeed;
            p.jumpBuffer=0;
        }
        fall(p,dt,gravity,movement.maxFallSpeed);
        if(!grounded && p.position.y>=RestY && p.jumpBuffer>0) {
            p.verticalSpeed=jumpSpeed;
            p.jumpBuffer=0;
        }
    }
    float speed=p.dashTime>0?movement.dashSpeed*p.facing:direction*(p.blocking?55:movement.runSpeed);
    const float moveTime=p.dodging() && movement.heldDashDuration>0 ? std::min(dt,p.dashTime) : dt;
    p.position.x=bound(p.position.x+speed*moveTime,Left,Right);
    p.dashTime=std::max(0.f,p.dashTime-dt);
    p.invulnerable=std::max(0.f,p.invulnerable-dt);
    if(!p.blocking && p.dashTime<=0) p.stamina=std::min(100.f,p.stamina+16*dt);
}

void addImpact(Arena& a,size_t index,int damage);
void updateEnemies(Arena& a,float dt,Character& hero) {
    Player& p=a.player;
    const bool frozen=p.timeStop.remaining>0;
    auto hitPlayer=[&](int amount,GuardResult guard,Vector2 contact) {
        int before=p.hp;
        hurt(p,hero.incomingDamage(amount),guard==GuardResult::Standard);
        if (p.hp<before) a.impact.shake=std::max(a.impact.shake,hero.onHurt(contact));
    };
    for(size_t index=0;index<a.enemies.size();++index) {
        Enemy& e=a.enemies[index];
        Reaction& motion=a.impact.reactions[index];
        if(e.hp<=0) {
            if(frozen) continue;
            e.effect={};
            e.forcedMoveTime=0;
            e.deadTime+=dt;
            if(e.deadTime>=RespawnTime) {
                e.hp=EnemyMaxHp; e.deadTime=0; e.windup=0;
                motion={};
                e.cooldown=0.5f;    // Does not attack the moment it appears
            }
            continue;
        }
        if(!frozen) e.forcedMoveTime=std::max(0.f,e.forcedMoveTime-dt);
        float enemyStep=dt;
        if(e.effect.remaining>0) {
            enemyStep-=std::min(dt,e.effect.remaining)*(1-e.effect.speed);
            e.effect.remaining-=dt;
            // Periodic hits use world time, without hit stop, knockback or a second damage bonus.
            while(dt>0 && e.effect.ticksLeft>0 &&
                  e.effect.remaining<=(e.effect.ticksLeft-1)*e.effect.tickInterval+.00001f) {
                int loss=std::min(e.hp,e.effect.tickDamage);
                if(frozen) {
                    e.storedDamage=std::min(e.hp,e.storedDamage+loss);
                    --e.effect.ticksLeft;
                    continue;
                }
                e.hp-=loss;
                int side=(--e.effect.ticksLeft%2)?1:-1;
                a.impact.numbers.push_back({{e.x+side*10,Deck-42.f},{side*18.f,-76},loss,0});
                a.impact.reactions[index].age=0;
                if(!e.hp) break;
            }
            if(!e.hp) { e.effect={}; continue; }
            if(e.effect.remaining<=0) e.effect={};
            if(e.effect.speed==0) continue;
        }
        if(frozen || enemyStep<=0) continue;
        motion.idle+=enemyStep;
        if(motion.recovery>=0) {
            motion.recovery+=enemyStep;
            if(motion.recovery>=SkeletonArt::Recovery) motion.recovery=-1;
        }
        const float walked=motion.distance;
        motion.distance=0;
        if(e.forcedMoveTime>0) { e.windup=0; continue; }
        e.cooldown=std::max(0.f,e.cooldown-enemyStep);
        if(!sees(e,p,PierLayer)) { e.windup=0; continue; }
        float dx=p.position.x-e.x;
        e.facing=dx>=0?1:-1;
        if(e.windup>0) {
            e.windup=std::max(0.f,e.windup-enemyStep);
            GuardResult guard=GuardResult::Standard;
            if(!e.archer) {
                Vector2 hand{e.x,Deck-17.f}, tip{e.x+33*e.facing,hand.y};
                guard=hero.intercept(p,{index,false,hand,tip,{0,0},12,e.windup},e);
            }
            if(e.windup>0 && guard!=GuardResult::Intercepted) continue;
            e.windup=0;
            if(e.archer) {
                Vector2 start{e.x+19*e.facing,Deck-17.f};
                float ax=p.position.x-start.x, ay=p.position.y-start.y;
                float length=std::max(1.f,std::sqrt(ax*ax+ay*ay));
                a.arrows.push_back({start,{ax/length*170,ay/length*170},index});
            } else if(guard!=GuardResult::Intercepted && std::abs(dx)<=33 && std::abs(p.position.y-RestY)<20)
                hitPlayer(12,guard,{p.position.x-7*e.facing,bound(Deck-17.f,p.position.y-10,p.position.y+10)});
            e.cooldown=e.archer?1.35f:0.88f;
            motion.recovery=0;
        } else if(!e.archer && std::abs(dx)>26) {
            float old=e.x;
            e.x=bound(e.x+e.facing*std::min(40*enemyStep,std::abs(dx)-26),Left,Right);
            if(e.x!=old) motion.distance=walked+std::abs(e.x-old);
        } else if(e.archer && motion.recovery<0 && e.cooldown>0 && std::abs(dx)<SkeletonArt::RetreatRange) {
            float old=e.x;
            e.x=bound(e.x-e.facing*std::min(40*enemyStep,SkeletonArt::RetreatRange-std::abs(dx)),Left,Right);
            if(e.x!=old) motion.distance=walked+std::abs(e.x-old);
        } else if(e.cooldown<=0 && !p.dodging()) e.windup=SkeletonArt::windup(e.archer);
    }
    if(frozen) {
        if(p.timeStop.advance(dt)) {
            p.timeStop={};
            for(size_t i=0;i<a.enemies.size();i++) {
                Enemy& e=a.enemies[i];
                int loss=std::min(e.hp,e.storedDamage);
                e.storedDamage=0;
                if(loss>0) {
                    e.hp-=loss;
                    addImpact(a,i,loss);
                }
            }
        }
        return; // Even arrows overlapping the player cannot hit during the stop.
    }
    for(Arrow& arrow:a.arrows) {
        Vector2 from=arrow.pos;
        arrow.pos.x+=arrow.velocity.x*dt; arrow.pos.y+=arrow.velocity.y*dt;
        GuardResult guard=hero.intercept(p,{arrow.source,true,from,arrow.pos,arrow.velocity,8,0},a.enemies[arrow.source]);
        if(guard==GuardResult::Intercepted) arrow.pos.x=-20;
        else if(!p.dodging() && CheckCollisionCircles(arrow.pos,2,p.position,10)) {
            hitPlayer(8,guard,arrow.pos); arrow.pos.x=-20;
        }
    }
    a.arrows.erase(std::remove_if(a.arrows.begin(),a.arrows.end(),[](const Arrow& arrow) {
        return arrow.pos.x<0 || arrow.pos.x>W || arrow.pos.y>Deck || arrow.pos.y<0;
    }),a.arrows.end());
}

float roll(int lo,int hi) { return float(GetRandomValue(lo,hi)); }
void addImpact(Arena& a,size_t index,int damage) {
    Impact& fx=a.impact;
    const Enemy& e=a.enemies[index];
    int dir=a.player.facing;
    if((e.x-a.player.position.x)*dir<-8) dir=-dir;      // Hit from behind the player: push it away, not through
    fx.stop=HitStopTime; fx.shake=ShakeTime;
    fx.reactions[index].age=0;
    fx.reactions[index].push=KnockSpeed*dir;
    Vector2 hit{e.x-4*dir,Deck-18.f};
    fx.waves.push_back({hit,dir,0});
    for(int i=0;i<18;i++) {         // Sparks thrown out in every direction, stronger along the hit
        float angle=(i*20+roll(-8,8))*DEG2RAD, speed=roll(90,190);
        float life=roll(16,34)/100;
        Vector2 v{std::cos(angle)*speed+60*dir,std::sin(angle)*speed};
        fx.sparks.push_back({{hit.x+v.x*0.12f,hit.y+v.y*0.12f},v,life,life,false});
    }
    for(int i=0;i<10;i++) {         // Dust swept along the planks by the shockwave
        float life=roll(25,45)/100;
        fx.sparks.push_back({{e.x,Deck-1.f},{(i%2?1:-1)*roll(40,130),-roll(4,30)},life,life,true});
    }
    fx.numbers.push_back({{e.x,Deck-44.f},{dir*roll(15,35),-105},damage,0});
}
// Compares enemy HP with the values from before the hero acted.
bool detectHits(Arena& a,const std::vector<Enemy>& before) {
    bool any=false;
    for(size_t i=0;i<a.enemies.size();i++) {
        Enemy& enemy=a.enemies[i];
        int damage=before[i].hp-enemy.hp;
        if(damage>0 && enemy.effect.bonusDamage>0) {
            float bonus=damage*enemy.effect.bonusDamage+enemy.effect.carry;
            int extra=int(std::round(bonus));
            enemy.effect.carry=bonus-extra;
            enemy.hp=std::max(0,enemy.hp-extra);
            damage=before[i].hp-enemy.hp;
        }
        if(a.player.timeStop.remaining>0) {
            // Heroes can also push, taunt or interrupt an enemy directly.
            enemy.x=before[i].x;
            enemy.facing=before[i].facing;
            enemy.windup=before[i].windup;
            enemy.cooldown=before[i].cooldown;
            enemy.forcedMoveTime=before[i].forcedMoveTime;
            if(damage>0) {
                enemy.hp=before[i].hp;
                enemy.storedDamage=std::min(enemy.hp,enemy.storedDamage+damage);
                a.impact.reactions[i].age=0;
            }
            continue;
        }
        if(damage>0) { addImpact(a,i,damage); any=true; }
    }
    return any;
}
void updateImpact(Arena& a,float dt) {
    Impact& fx=a.impact;
    for(size_t i=0;i<a.enemies.size();i++) {
        Reaction& r=fx.reactions[i];
        r.age+=dt;
        if(a.enemies[i].effect.speed==0 || a.enemies[i].forcedMoveTime>0 || a.player.timeStop.remaining>0) r.push=0;
        a.enemies[i].x=bound(a.enemies[i].x+r.push*dt,Left,Right);
        r.push*=std::exp(-KnockDrag*dt);
    }
    if(dt>0) fx.shake=std::max(0.f,fx.shake-dt);
    for(Wave& w:fx.waves) w.age+=dt;
    for(Spark& s:fx.sparks) {
        s.life-=dt;
        s.pos.x+=s.velocity.x*dt; s.pos.y=std::min(s.pos.y+s.velocity.y*dt,Deck-1.f);
        float drag=std::exp(-5*dt);
        s.velocity.x*=drag; s.velocity.y*=drag;
    }
    for(DamageNumber& n:fx.numbers) {
        n.age+=dt; n.velocity.y+=240*dt;
        n.pos.x+=n.velocity.x*dt; n.pos.y+=n.velocity.y*dt;
    }
    fx.waves.erase(std::remove_if(fx.waves.begin(),fx.waves.end(),[](const Wave& w){return w.age>=WaveTime;}),fx.waves.end());
    fx.sparks.erase(std::remove_if(fx.sparks.begin(),fx.sparks.end(),[](const Spark& s){return s.life<=0;}),fx.sparks.end());
    fx.numbers.erase(std::remove_if(fx.numbers.begin(),fx.numbers.end(),[](const DamageNumber& n){return n.age>=NumberTime;}),fx.numbers.end());
}
void drawImpact(const Impact& fx) {
    for(const Wave& w:fx.waves) {
        float t=w.age/WaveTime, grow=1-(1-t)*(1-t)*(1-t), fade=1-t;
        if(w.age<0.06f) DrawCircleV(w.pos,6-w.age*90,WHITE);
        // Round blast, then a wide crescent racing ahead along the hit
        float r=19+30*grow, thick=5*fade;
        DrawRing(w.pos,r-thick,r,0,360,64,Fade(ink(0xffb25e),0.8f*fade));
        DrawRing(w.pos,r-thick*0.45f,r,0,360,64,Fade(WHITE,0.95f*fade));
        float front=26+52*grow, middle=w.dir>0?0.f:180.f;
        for(int i=-13;i<13;i++) {       // Thick in the middle, sharp at both tips
            float edge=9*fade*std::cos((i+0.5f)/13*PI/2), from=middle+i*5;
            DrawRing(w.pos,front-edge,front,from,from+5,2,Fade(ink(0xff8a4a),0.75f*fade));
            DrawRing(w.pos,front-edge*0.4f,front,from,from+5,2,Fade(ink(0xfff3d0),fade));
        }
    }
    for(const Spark& s:fx.sparks) {
        float t=s.life/s.maxLife;
        if(s.dust) DrawCircleV(s.pos,3.5f-2*t,Fade(ink(0xf0dcbc),0.7f*t));
        else DrawLineEx({s.pos.x-s.velocity.x*0.05f,s.pos.y-s.velocity.y*0.05f},s.pos,0.6f+1.2f*t,Fade(ink(0xfff0b8),t));
    }
    for(const DamageNumber& n:fx.numbers) {
        const char* text=TextFormat("%d",n.value);
        float size=n.age<0.12f?24-n.age/0.12f*8:16;     // Pops in large, then settles
        float alpha=std::min(1.f,(NumberTime-n.age)/0.25f);
        Font font=GetFontDefault();
        Vector2 area=MeasureTextEx(font,text,size,2);
        Vector2 at{n.pos.x-area.x/2,n.pos.y-area.y/2};
        for(int y=-1;y<=1;y++) for(int x=-1;x<=1;x++) if(x||y)
            DrawTextEx(font,text,{at.x+x,at.y+y},size,2,Fade(ink(0x3a1420),alpha));
        DrawTextEx(font,text,at,size,2,Fade(ink(0xffe066),alpha));
    }
}
// The local player's view. Shakes the world; the slight zoom hides the picture edges while it
// moves. A perfect block by this player also zooms in on them.
Camera2D viewCamera(const Impact& fx,const Player& local,bool showParry) {
    float parry=showParry?local.perfectTime:0;
    float since=PerfectTime-parry;
    float focus=parry>0?perfectAmount(local)*bound(since/PerfectEaseIn,0,1):0;
    float jolt=parry>0?PerfectShake*bound(1-since/PerfectShakeTime,0,1):0;
    float size=fx.stop>0?0:std::max(ShakeSize*fx.shake/ShakeTime,jolt), t=(fx.shake+parry)*100;
    float closeUp=bound(local.deadTime/DeathZoomTime,0,1);
    closeUp*=closeUp*(3-2*closeUp);
    float zoom=(1+2*size/H)*(1+PerfectZoom*focus+DeathZoom*closeUp);
    focus=std::max(focus,closeUp);
    float halfW=(W/2.f+size)/zoom, halfH=(H/2.f+size)/zoom;     // Keeps the view inside the picture
    Camera2D camera{};
    camera.target={bound(W/2.f+(local.position.x-W/2.f)*focus,halfW,W-halfW),
                   bound(H/2.f+(local.position.y-DeathViewUp*closeUp-H/2.f)*focus,halfH,H-halfH)};
    camera.zoom=RenderScale*zoom;
    camera.offset={(W/2.f+size*std::sin(t))*RenderScale,(H/2.f+size*std::sin(t*1.3f+1))*RenderScale};
    return camera;
}

void meter(int x,int y,int width,int height,float amount,unsigned bright,unsigned dark) {
    box(x,y,width,height,0x162c39);box(x+1,y+1,width-2,height-2,dark);
    int fill=int((width-2)*bound(amount,0,100)/100);
    box(x+1,y+1,fill,height-2,bright);
    if(height>=5) DrawRectangle(x+1,y+1,fill,1,Fade(WHITE,.32f));
}
void hud(const Player& p,bool showHints) {
    box(8,8,133,49,0x243444);box(8,8,3,49,0xcfa66c);
    DrawText("HP",16,12,10,ink(0xf1d5b4));
    DrawText(TextFormat("%d / 100",p.hp),69,12,10,RAYWHITE);
    meter(16,24,117,7,p.hp,0xe27168,0x66444b);
    DrawText("MP",16,32,10,ink(0xb7daed));meter(38,34,95,5,p.mana,0x62b5da,0x405667);
    DrawText("ST",16,44,10,ink(0xf1d3a1));meter(38,46,95,5,p.stamina,0xe5b966,0x665b4c);
    if (!showHints) return;
    box(434,8,198,100,0x243444);box(434,8,3,100,0xcfa66c);
    const char* keys[]={"A D","W / SPACE","S / SHIFT","LMB","RMB","Q E R / F","1 2 3 4","T"};
    const char* actions[]={"Move","Jump","Drop / Dash","Attack","Tap parry / Hold block","Skills / Ultimate","Switch hero","Reset training"};
    for(int i=0;i<8;i++){
        DrawText(keys[i],442,13+12*i,10,ink(0xf5cc8b));
        DrawText(actions[i],505,13+12*i,10,ink(0xe0ebdf));
    }
}

// ---------- Skill bar: pixel art, drawn one logical pixel at a time ----------
constexpr float SkillPopTime=0.3f, SkillSweepTime=0.45f, SkillGlowTime=0.6f, SkillCountdown=3;
const char* glyph(char c) {     // 3x5 pixel font, row by row
    switch(c) {
        case '0': return "111101101101111"; case '1': return "010110010010111"; case '2': return "111001111100111";
        case '3': return "111001111001111"; case '4': return "101101111001001"; case '5': return "111100111001111";
        case '6': return "111100111101111"; case '7': return "111001010010010"; case '8': return "111101111101111";
        case '9': return "111101111001111"; case '.': return "000000000000010"; case 'S': return "111100111001111";
        case 'H': return "101101111101101"; case 'I': return "111010010010111"; case 'F': return "111100110100100";
        case 'T': return "111010010010010"; case 'Q': return "111101101111001"; case 'E': return "111100110100111";
        case 'R': return "110101110101101"; default: return "000000000000000";
    }
}
void dot(float x,float y,Color c,float alpha=1) { DrawRectangle(int(std::round(x)),int(std::round(y)),1,1,Fade(c,alpha)); }
void pixelText(const char* s,int cx,int y,int size,Color c) {   // Centred, with a dark outline
    int n=int(std::strlen(s)), x=cx-(n*4*size-size)/2;
    for(int pass=0;pass<2;pass++) for(int i=0;i<n;i++) {
        const char* g=glyph(s[i]);
        for(int k=0;k<15;k++) if(g[k]=='1') for(int a=0;a<size;a++) for(int b=0;b<size;b++) {
            int px=x+(i*4+k%3)*size+a, py=y+(k/3)*size+b;
            if(pass==1) { dot(px,py,c); continue; }
            for(int ox=-1;ox<=1;ox++) for(int oy=-1;oy<=1;oy++) if(size>1 || !ox || !oy) dot(px+ox,py+oy,ink(0x100c14));
        }
    }
}
// remain: part of the cooldown still to go (0..1); left: seconds; ready: time since it came off cooldown
void skillSlot(int cx,int cy,int r,const char* key,float remain,float left,float ready,Image icon) {
    const Color edge=ink(0x1b2533), fill=ink(0x243444), top=ink(0x2e4256), rim=ink(0xffdb9f), rim2=ink(0xb98a52);
    const Color shade=ink(0x0e141c), glow=ink(0xfff3c4), gold=ink(0xffc23a);
    bool fresh=ready>=0 && ready<SkillGlowTime;
    float R=r*(ready>=0 && ready<SkillPopTime?1+0.22f*std::sin(PI*ready/SkillPopTime):1);   // Pops when ready
    float sweep=2*PI*(1-remain);
    int size=int(std::ceil(R))+5;
    for(int y=-size;y<=size;y++) for(int x=-size;x<=size;x++) {
        float d=std::hypot(float(x),float(y));
        if(d>R+1.5f) {      // Gold halo just after it is ready
            if(fresh && d<R+5) dot(cx+x,cy+y,gold,(1-ready/SkillGlowTime)*(1-(d-R-1.5f)/3.5f)*0.8f);
            continue;
        }
        if(d>R+0.5f) { dot(cx+x,cy+y,edge); continue; }
        if(d>R-0.5f) { dot(cx+x,cy+y,fresh?glow:rim); continue; }
        if(d>R-1.5f) { dot(cx+x,cy+y,fresh?gold:rim2); continue; }
        if(d>R-2.5f) { dot(cx+x,cy+y,edge); continue; }
        dot(cx+x,cy+y,y<-R*0.3f?top:fill);
        if(icon.data) {
            int u=int(std::round(x*r/R))+icon.width/2, v=int(std::round(y*r/R))+icon.height/2;
            if(u>=0 && u<icon.width && v>=0 && v<icon.height) {
                Color pixel=GetImageColor(icon,u,v);
                if(pixel.a) dot(cx+x,cy+y,pixel,pixel.a/255.f);
            }
        } else if(std::abs(std::abs(x)+std::abs(y)-std::round(R*0.45f))<0.5f) dot(cx+x,cy+y,rim2,0.6f);
        float angle=std::atan2(float(x),float(-y));        // Clockwise from 12 o'clock
        if(angle<0) angle+=2*PI;
        if(remain>0 && angle>=sweep) dot(cx+x,cy+y,shade,0.72f);
        if(ready>=0 && ready<SkillSweepTime) {             // A band of light sweeps across once
            float s=x+y*0.6f-(-R*1.4f+ready/SkillSweepTime*R*2.8f);
            if(std::abs(s)<2.2f) dot(cx+x,cy+y,WHITE,std::abs(s)<1?0.85f:0.45f);
        }
    }
    if(remain>0 && remain<1) for(float d=0;d<R-2.5f;d+=0.5f) dot(cx+std::sin(sweep)*d,cy-std::cos(sweep)*d,rim,0.85f);
    if(remain>0 && left<=SkillCountdown) {
        int big=r>12?2:1;
        if(icon.data) DrawRectangle(cx-6*big,cy-2*big-1,12*big+1,5*big+2,Fade(shade,.78f));
        pixelText(TextFormat("%.1f",std::ceil(left*10)/10),cx,cy-2*big,big,WHITE);
    }
    int width=int(std::strlen(key))*4+3, ky=cy+r+4;
    DrawRectangle(cx-width/2,ky,width,9,edge); DrawRectangle(cx-width/2+1,ky+1,width-2,7,fill);
    pixelText(key,cx,ky+2,1,rim);
}
void skillBar(const Player& p,const Character& hero) {
    const float dashCost=hero.movementSettings().dashCost;
    struct Slot { const char* key; int x, r; int skill; };     // skill -1 = the shared dash
    const Slot slots[]={{"SHIFT",-62,11,-1},{"Q",-34,11,SkillQ},{"F",0,16,Ultimate},{"E",34,11,SkillE},{"R",62,11,SkillR}};
    for(const Slot& s:slots) {
        int cy=322-(s.r-11);
        const Cooldown& c=s.skill<0?p.dash:p.skills[s.skill];
        const Image icon=hero.skillIcon(s.skill);
        if(s.skill<0 && c.ready() && p.stamina<dashCost) skillSlot(W/2+s.x,cy,s.r,s.key,1,99,-1,icon);
        else skillSlot(W/2+s.x,cy,s.r,s.key,c.total>0?c.left/c.total:0,c.left,c.readyAge,icon);
    }
}
void tickSkills(Player& p,float step,float dt) {
    for(Cooldown* cd:{&p.dash,&p.skills[0],&p.skills[1],&p.skills[2],&p.skills[3]}) {
        Cooldown& c=*cd;
        if(c.left>0) { c.left=std::max(0.f,c.left-step); if(c.left<=0) c.readyAge=0; }
        else if(c.readyAge>=0) c.readyAge+=dt;
    }
}


void render(const Arena& a,const Character& hero,const SkeletonArt& art,float time) {
    scenery(time); pier();
    const TimeStop& stop=a.player.timeStop;
    if(stop.background) stop.background(float(stop.remaining));
    for(size_t i=0;i<a.enemies.size();i++) {
        const Enemy& e=a.enemies[i];
        const Reaction& motion=a.impact.reactions[i];
        float age=motion.age, death=e.hp<=0?e.deadTime:-1;
        if(death>=SkeletonArt::DeathTime+CorpseTime) continue;
        float alpha=1-std::max(0.f,death-SkeletonArt::DeathTime)/CorpseTime;
        DrawEllipse(int(e.x),Deck-1,12,2,Fade(ink(0x735957),alpha));
        const Texture2D& frame=art.frames[e.archer];
        // Squashed by the blow, then wobbles back to shape around its feet
        float squash=death<0 && age<0.6f && stop.remaining<=0?0.38f*std::exp(-8*age)*std::cos(32*age):0;
        float sx=1-squash, sy=1+squash*0.7f;
        float strike=SkeletonArt::windup(e.archer);
        float attack=e.windup>0?strike-e.windup:motion.recovery>=0?strike+motion.recovery:-1;
        Rectangle source=SkeletonArt::pose(e.archer,e.facing,motion.idle,motion.distance,attack,death);
        Rectangle dest{std::round(e.x)-32*sx,Deck-48*sy,64*sx,64*sy};
        DrawTexturePro(frame,source,dest,{0,0},0,Fade(WHITE,alpha));
        if(age<FlashTime) DrawTexturePro(art.white[e.archer],source,dest,{0,0},0,Fade(WHITE,alpha*(1-age/FlashTime)));
        if(e.hp>0 && e.effect.draw) e.effect.draw(e.x,e.effect.remaining);
        if(e.hp>0 && stop.spirit)
            stop.spirit(float(stop.remaining),frame,art.white[e.archer],source,dest,
                        e.storedDamage,e.x-stop.casterX);
        if(e.hp>0 && e.hp<EnemyMaxHp) meter(int(e.x)-12,Deck-38,24,3,e.hp*100.f/EnemyMaxHp,0xe08a78,0x5b4752);
    }
    const Player& p=a.player;
    DrawEllipse(int(p.position.x),Deck-1,8,2,Fade(ink(0x735957),p.shadow));
    hero.draw(p);
    for(auto& arrow:a.arrows){
        float vx=arrow.velocity.x/170,vy=arrow.velocity.y/170;
        DrawLineEx({arrow.pos.x-12*vx,arrow.pos.y-12*vy},arrow.pos,1,ink(0x5a4444));
        DrawCircleV(arrow.pos,2,ink(0xf9edbf));
    }
    drawImpact(a.impact);
}
void overlay(const Arena& a,const Character& hero) {
    const Player& p=a.player;
    hud(p,hero.showControlHints());
    skillBar(p,hero);
    if(!p.hp){
        const char* message="You fell";
        box(225,50,190,45,0x243444);    // High enough not to cover the death close-up
        DrawText(message,(W-MeasureText(message,16))/2,56,16,ink(0xffdb9f));
        DrawText("Press T to train again",264,81,10,RAYWHITE);
    }
}
} // namespace

// ---------- The same rules for levels from the editor (hero_rules.h) ----------
CharacterFactory heroFactory(const char* id) { return findHero(id); }
float heroStep(Player& p,float dt) {
    float step=dt*(1-(1-PerfectSlow)*perfectAmount(p));
    p.perfectTime=std::max(0.f,p.perfectTime-dt);
    return step;
}
void heroMove(Player& p,float dt,const MovementSettings& movement) { movePlayer(p,dt,movement); }
void heroHurt(Player& p,int damage,bool canGuard) { hurt(p,damage,canGuard); }
void heroSkills(Player& p,float step,float dt) { tickSkills(p,step,dt); }
void heroHud(const Player& p,const Character& hero) { hud(p,false); skillBar(p,hero); }
// Every hit is a small pier of its own, drawn at the height of the enemy
struct HitEffects::Data {
    struct Hit { Arena arena; float down, age; };
    std::vector<Hit> hits;
    Impact screen;      // Only stop and shake
};
HitEffects::HitEffects():data(new Data) {}
HitEffects::~HitEffects()=default;
void HitEffects::add(const Player& p,Vector2 enemy,int damage) {
    data->hits.push_back({});
    Data::Hit& hit=data->hits.back();
    hit.arena.player=p;
    hit.arena.enemies={{false,enemy.x}};
    hit.arena.impact.reactions.resize(1);
    addImpact(hit.arena,0,damage);
    hit.down=enemy.y-RestY; hit.age=0;
    data->screen.stop=HitStopTime; data->screen.shake=ShakeTime;
}
void HitEffects::shake(float seconds) { data->screen.shake=std::max(data->screen.shake,seconds); }
float HitEffects::step(float dt) {
    float step=data->screen.stop>0?0:dt;
    data->screen.stop=std::max(0.f,data->screen.stop-dt);
    return step;
}
void HitEffects::update(float step) {
    data->screen.shake=std::max(0.f,data->screen.shake-step);
    for(Data::Hit& hit:data->hits) { hit.arena.enemies[0].effect.speed=0; updateImpact(hit.arena,step); hit.age+=step; }
    data->hits.erase(std::remove_if(data->hits.begin(),data->hits.end(),[](const Data::Hit& hit){return hit.age>=1;}),data->hits.end());
}
void HitEffects::draw() const {
    for(const Data::Hit& hit:data->hits) { rlPushMatrix(); rlTranslatef(0,hit.down,0); drawImpact(hit.arena.impact); rlPopMatrix(); }
}
Camera2D HitEffects::camera(const Player& p,Vector2 view,bool parryCamera) const {
    Player local=p;
    local.position={p.position.x-view.x,p.position.y-view.y};
    Camera2D camera=viewCamera(data->screen,local,parryCamera);
    camera.target.x+=view.x; camera.target.y+=view.y;
    return camera;
}

int main(int argc,char** argv) {
    // --hero <id> starts straight away with that hero; without it the hero select screen opens
    const char* chosen=argc==3 && std::strcmp(argv[1],"--hero")==0?argv[2]:nullptr;
    bool editing=argc==2 && std::strcmp(argv[1],"--editor")==0, myLevels=false;
    if(chosen && !findHero(chosen)) { TraceLog(LOG_ERROR,"Unknown hero: %s",chosen); return 1; }
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(W*RenderScale,H*RenderScale,"Together We Die Again | Saltwind Pier");
#ifdef _WIN32
    disableGameWindowIme(GetWindowHandle());
#endif
    SetWindowMinSize(W,H); SetTargetFPS(60);
    // A 1080p screen has no room for a title bar around 1920x1080: go borderless instead.
    int monitor=GetCurrentMonitor();
    if(GetMonitorWidth(monitor)<=W*RenderScale || GetMonitorHeight(monitor)<=H*RenderScale) ToggleBorderlessWindowed();
    while(!chosen) {
        if(editing && !runLevelEditor()) break;     // Level editor (level_editor.cpp); window closed
        if(myLevels && !runLevelSelect()) break;    // Levels from the editor (level_select.cpp)
        chosen=selectHero(heroSlots[0]);            // Hero select screen (hero_select.cpp)
        editing=chosen==LevelEditorChoice; myLevels=chosen==MyLevelsChoice;
        if(!editing && !myLevels) break;
        chosen=nullptr;
    }
    if(!chosen) { CloseWindow(); return 0; }        // Closed the window on the select screen
    CharacterFactory factory=findHero(chosen);
    SkeletonArt art;
    if(!art.load()){art.unload(); CloseWindow(); return 1;}
    RenderTexture2D canvas=LoadRenderTexture(W*RenderScale,H*RenderScale);
    SetTextureFilter(canvas.texture,TEXTURE_FILTER_BILINEAR);
    Camera2D uiCamera{}; uiCamera.zoom=RenderScale;
    Arena arena; std::unique_ptr<Character> hero(factory());
    float time=0;
    while(!WindowShouldClose()){
        float dt=std::min(GetFrameTime(),1.f/30);
        if(IsKeyPressed(KEY_M)) toggleMute();
        if(IsKeyPressed(KEY_T)){
            bool wasDead=arena.player.hp<=0;
            arena=Arena{};
            hero.reset(factory());
            if(wasDead) hero->onRevive();
        }
        for(int i=0;i<4;i++) if(IsKeyPressed(KEY_ONE+i) && arena.player.hp>0) {
            CharacterFactory next=findHero(heroSlots[i]);
            if(!next || next==factory) continue;    // Empty slot or already playing this hero
            factory=next;
            arena.player.dashTime=0;                // A dash does not carry over to the new hero
            arena.player.airDashDir={};
            arena.player.airDashUsed=false;
            arena.player.dashCanExtend=false;
            arena.player.jumpBuffer=0;
            for(Cooldown& c:arena.player.skills) c=Cooldown{};  // Nor do the old hero's cooldowns
            arena.player.dash=Cooldown{};
            hero.reset(factory());
        }
        // Hit stop: time stands still (step 0), but key presses and clicks are still read
        Impact& fx=arena.impact;
        fx.reactions.resize(arena.enemies.size());
        float step=fx.stop>0?0:dt;
        fx.stop=std::max(0.f,fx.stop-dt);
        time=std::fmod(time+step,3600.f);
        if(arena.player.hp>0){
            const auto before=arena.enemies;
            // A perfect block slows only the player who made it
            float playerStep=step*(1-(1-PerfectSlow)*perfectAmount(arena.player));
            arena.player.perfectTime=std::max(0.f,arena.player.perfectTime-step);
            movePlayer(arena.player,playerStep,hero->movementSettings());
            hero->update(arena.player,arena.enemies,playerStep);
            tickSkills(arena.player,playerStep,dt);
            if(detectHits(arena,before)) step=0;
            updateEnemies(arena,step,*hero);
        } else {
            arena.player.deadTime+=step;
            fall(arena.player,step);    // Killed in the air: lands first
            hero->updateDead(arena.player,step);
        }
        updateImpact(arena,step);
        BeginTextureMode(canvas); ClearBackground(BLACK);
        BeginMode2D(viewCamera(fx,arena.player,hero->useParryCamera())); render(arena,*hero,art,time); EndMode2D();
        BeginMode2D(uiCamera); hero->drawScreenEffects(); overlay(arena,*hero); EndMode2D(); EndTextureMode();
        float scale=std::min(GetScreenWidth()/float(W),GetScreenHeight()/float(H));
        BeginDrawing(); ClearBackground(ink(0x1c2835));
        // The finished picture is opaque: copy it as is, or see-through effects turn grey
        rlDrawRenderBatchActive(); rlDisableColorBlend();
        DrawTexturePro(canvas.texture,{0,0,float(canvas.texture.width),-float(canvas.texture.height)},
            {(GetScreenWidth()-W*scale)/2,(GetScreenHeight()-H*scale)/2,W*scale,H*scale},{0,0},0,WHITE);
        rlDrawRenderBatchActive(); rlEnableColorBlend();
        EndDrawing();
    }
    hero.reset(); art.unload(); UnloadRenderTexture(canvas); CloseWindow();
    return 0;
}

//lmk
