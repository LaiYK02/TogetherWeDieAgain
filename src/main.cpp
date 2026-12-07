#include "character.h"
#include <cmath>
#include <cstring>
#include <memory>
#include <string>

namespace {
// Game logic uses a 640x360 grid; everything is drawn RenderScale times larger (1920x1080).
constexpr int W = 640, H = 360, Deck = 264, RenderScale = 3;
constexpr float RestY = Deck - 22, Left = 17, Right = W - 17;
constexpr int PierLayer = 0;
constexpr float SwordSight = 155, BowSight = 218;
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

struct Arrow { Vector2 pos, velocity; };
struct Arena {
    Player player;
    std::vector<Enemy> enemies{{false,416},{true,557}};
    std::vector<Arrow> arrows;
};
bool sees(const Enemy& e,const Player& p,int layer) {
    return e.platform==layer && std::abs(e.x-p.position.x)<=(e.archer?BowSight:SwordSight)
        && std::abs(p.position.y-RestY)<=50;
}
// Keys 1-4 pick these heroes. To add one, put its RegisterCharacter id in a free slot.
const char* const heroSlots[]={"sorcerer_supreme","enjin",nullptr,nullptr};
CharacterFactory findHero(const char* id) {
    if(id) for(const auto& entry:characters())
        if(std::strcmp(id,entry.id)==0) return entry.create;
    return nullptr;
}
void hurt(Player& p,int damage) {
    if(p.invulnerable>0 || p.hp<=0) return;
    if(p.blocking && p.stamina>=10) { p.stamina-=10; return; }
    p.hp=std::max(0,p.hp-damage);
    p.invulnerable=0.42f;
}
void movePlayer(Player& p,float dt) {
    int direction=int(IsKeyDown(KEY_D))-int(IsKeyDown(KEY_A));
    if(p.dashTime<=0 && direction) p.facing=direction;
    if(IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) p.guardTime+=dt;
    if(IsMouseButtonReleased(MOUSE_BUTTON_RIGHT)) {
        if(p.guardTime<0.16f && p.stamina>=12) { p.invulnerable=0.24f; p.stamina-=12; }
        p.guardTime=0;
    }
    p.blocking=IsMouseButtonDown(MOUSE_BUTTON_RIGHT) && p.guardTime>=0.16f && p.stamina>=10;
    if(IsKeyPressed(KEY_LEFT_SHIFT) && p.stamina>=22) {
        p.stamina-=22; p.dashTime=0.14f;
    }
    if((IsKeyPressed(KEY_SPACE)||IsKeyPressed(KEY_W)) && p.position.y>=RestY)
        p.verticalSpeed=-222;
    p.verticalSpeed+=(IsKeyDown(KEY_S)?1000:510)*dt;
    p.position.y=bound(p.position.y+p.verticalSpeed*dt,12,RestY);
    if(p.position.y>=RestY) p.verticalSpeed=0;
    float speed=p.dashTime>0?320*p.facing:direction*(p.blocking?55:110);
    p.position.x=bound(p.position.x+speed*dt,Left,Right);
    p.dashTime=std::max(0.f,p.dashTime-dt);
    p.invulnerable=std::max(0.f,p.invulnerable-dt);
    if(!p.blocking && p.dashTime<=0) p.stamina=std::min(100.f,p.stamina+16*dt);
}

void updateEnemies(Arena& a,float dt) {
    Player& p=a.player;
    for(Enemy& e:a.enemies) {
        if(e.hp<=0) continue;
        e.cooldown=std::max(0.f,e.cooldown-dt);
        if(!sees(e,p,PierLayer)) { e.windup=0; continue; }
        float dx=p.position.x-e.x;
        e.facing=dx>=0?1:-1;
        if(e.windup>0) {
            e.windup=std::max(0.f,e.windup-dt);
            if(e.windup>0) continue;
            if(e.archer) {
                Vector2 start{e.x+19*e.facing,Deck-17.f};
                float ax=p.position.x-start.x, ay=p.position.y-start.y;
                float length=std::max(1.f,std::sqrt(ax*ax+ay*ay));
                a.arrows.push_back({start,{ax/length*170,ay/length*170}});
            } else if(std::abs(dx)<=33 && std::abs(p.position.y-RestY)<20) hurt(p,12);
            e.cooldown=e.archer?1.35f:0.88f;
        } else if(!e.archer && std::abs(dx)>26) {
            e.x=bound(e.x+e.facing*std::min(40*dt,std::abs(dx)-26),Left,Right);
        } else if(e.cooldown<=0) e.windup=e.archer?0.55f:0.34f;
    }
    for(Arrow& arrow:a.arrows) {
        arrow.pos.x+=arrow.velocity.x*dt; arrow.pos.y+=arrow.velocity.y*dt;
        if(CheckCollisionCircles(arrow.pos,2,p.position,10)) {
            hurt(p,8); arrow.pos.x=-20;
        }
    }
    a.arrows.erase(std::remove_if(a.arrows.begin(),a.arrows.end(),[](const Arrow& arrow) {
        return arrow.pos.x<0 || arrow.pos.x>W || arrow.pos.y>Deck || arrow.pos.y<0;
    }),a.arrows.end());
}

void meter(int x,int y,int width,int height,float amount,unsigned bright,unsigned dark) {
    box(x,y,width,height,0x162c39);box(x+1,y+1,width-2,height-2,dark);
    int fill=int((width-2)*bound(amount,0,100)/100);
    box(x+1,y+1,fill,height-2,bright);
    if(height>=5) DrawRectangle(x+1,y+1,fill,1,Fade(WHITE,.32f));
}
void hud(const Player& p) {
    box(8,8,133,49,0x243444);box(8,8,3,49,0xcfa66c);
    DrawText("HP",16,12,10,ink(0xf1d5b4));
    DrawText(TextFormat("%d / 100",p.hp),69,12,10,RAYWHITE);
    meter(16,24,117,7,p.hp,0xe27168,0x66444b);
    DrawText("MP",16,32,10,ink(0xb7daed));meter(38,34,95,5,p.mana,0x62b5da,0x405667);
    DrawText("ST",16,44,10,ink(0xf1d3a1));meter(38,46,95,5,p.stamina,0xe5b966,0x665b4c);
    box(434,8,198,100,0x243444);box(434,8,3,100,0xcfa66c);
    const char* keys[]={"A D","W / SPACE","S / SHIFT","LMB","RMB","Q E R F","1 2 3 4","T"};
    const char* actions[]={"Move","Jump","Drop / Dash","Attack","Tap parry / Hold block","Skill slots","Switch hero","Reset training"};
    for(int i=0;i<8;i++){
        DrawText(keys[i],442,13+12*i,10,ink(0xf5cc8b));
        DrawText(actions[i],505,13+12*i,10,ink(0xe0ebdf));
    }
}

struct SkeletonArt {
    Texture2D frames[2][2]{};
    bool load(){
        const char* names[]={"swordsman","archer"};
        const char* poses[]={"ready","attack"};
        bool ok=true;
        for(int i=0;i<2;i++) for(int j=0;j<2;j++) {
            std::string path=std::string(GetApplicationDirectory())+"resources/skeletons/"+names[i]+"_"+poses[j]+".png";
            frames[i][j]=LoadTexture(path.c_str());
            ok=ok && frames[i][j].width==256 && frames[i][j].height==256;
        }
        return ok;
    }
    void unload(){ for(auto& pair:frames) for(auto& t:pair) if(t.id) UnloadTexture(t); }
};

void render(const Arena& a,const Character& hero,const SkeletonArt& art,float time) {
    scenery(time); pier();
    for(const Enemy& e:a.enemies) if(e.hp>0) {
        DrawEllipse(int(e.x),Deck-1,12,2,ink(0x735957));
        const Texture2D& frame=art.frames[e.archer][e.windup>0];
        DrawTexturePro(frame,{0,0,e.facing<0?256.f:-256.f,256},{std::round(e.x)-32,Deck-48.f,64,64},{0,0},0,WHITE);
        if(e.hp<60) meter(int(e.x)-12,Deck-38,24,3,e.hp*100.f/60,0xe08a78,0x5b4752);
    }
    const Player& p=a.player;
    DrawEllipse(int(p.position.x),Deck-1,8,2,ink(0x735957));
    hero.draw(p);
    if(p.blocking || p.invulnerable>0) DrawRing(p.position,12.5f,13.5f,0,360,48,ink(0xcff9f6));
    for(auto& arrow:a.arrows){
        float vx=arrow.velocity.x/170,vy=arrow.velocity.y/170;
        DrawLineEx({arrow.pos.x-12*vx,arrow.pos.y-12*vy},arrow.pos,1,ink(0x5a4444));
        DrawCircleV(arrow.pos,2,ink(0xf9edbf));
    }
    hud(p);
    if(!p.hp || std::none_of(a.enemies.begin(),a.enemies.end(),[](const Enemy& e){return e.hp>0;})){
        const char* message=p.hp?"Training complete":"You fell";
        box(225,146,190,45,0x243444);
        DrawText(message,(W-MeasureText(message,16))/2,152,16,ink(0xffdb9f));
        DrawText("Press T to train again",264,177,10,RAYWHITE);
    }
}
} // namespace

int main(int argc,char** argv) {
    const char* chosen=argc==3 && std::strcmp(argv[1],"--hero")==0?argv[2]:"sorcerer_supreme";
    CharacterFactory factory=findHero(chosen);
    if(!factory) { TraceLog(LOG_ERROR,"Unknown hero: %s",chosen); return 1; }
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(W*RenderScale,H*RenderScale,"Together We Die Again | Saltwind Pier");
    SetWindowMinSize(W,H); SetTargetFPS(60);
    // A 1080p screen has no room for a title bar around 1920x1080: go borderless instead.
    int monitor=GetCurrentMonitor();
    if(GetMonitorWidth(monitor)<=W*RenderScale || GetMonitorHeight(monitor)<=H*RenderScale) ToggleBorderlessWindowed();
    SkeletonArt art;
    if(!art.load()){art.unload(); CloseWindow(); return 1;}
    RenderTexture2D canvas=LoadRenderTexture(W*RenderScale,H*RenderScale);
    SetTextureFilter(canvas.texture,TEXTURE_FILTER_BILINEAR);
    Camera2D camera{}; camera.zoom=RenderScale;
    Arena arena; std::unique_ptr<Character> hero(factory());
    float time=0;
    while(!WindowShouldClose()){
        float dt=std::min(GetFrameTime(),1.f/30);
        time=std::fmod(time+dt,3600.f);
        if(IsKeyPressed(KEY_T)){ arena=Arena{}; hero.reset(factory()); }
        for(int i=0;i<4;i++) if(IsKeyPressed(KEY_ONE+i) && arena.player.hp>0) {
            CharacterFactory next=findHero(heroSlots[i]);
            if(!next || next==factory) continue;    // Empty slot or already playing this hero
            factory=next;
            arena.player.dashTime=0;                // A dash does not carry over to the new hero
            hero.reset(factory());
        }
        if(arena.player.hp>0){
            movePlayer(arena.player,dt);
            hero->update(arena.player,arena.enemies,dt);
            updateEnemies(arena,dt);
        }
        BeginTextureMode(canvas); ClearBackground(BLACK);
        BeginMode2D(camera); render(arena,*hero,art,time); EndMode2D(); EndTextureMode();
        float scale=std::min(GetScreenWidth()/float(W),GetScreenHeight()/float(H));
        BeginDrawing(); ClearBackground(ink(0x1c2835));
        DrawTexturePro(canvas.texture,{0,0,float(canvas.texture.width),-float(canvas.texture.height)},
            {(GetScreenWidth()-W*scale)/2,(GetScreenHeight()-H*scale)/2,W*scale,H*scale},{0,0},0,WHITE);
        EndDrawing();
    }
    hero.reset(); art.unload(); UnloadRenderTexture(canvas); CloseWindow();
    return 0;
}

//lmk