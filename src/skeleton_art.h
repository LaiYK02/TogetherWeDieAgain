#pragma once
#include "raylib.h"
#include <algorithm>
#include <cmath>
#include <string>

// Both the pier and playable levels use the same frame for the body, flash and spirit.
struct SkeletonArt {
    static constexpr float DeathTime=.78f, Recovery=.25f, RetreatRange=80;
    Texture2D frames[2]{}, white[2]{};

    bool load() {
        for(int i=0;i<2;i++) {
            std::string path=std::string(GetApplicationDirectory())+"resources/skeletons/"+
                             (i?"archer":"swordsman")+"_motion.png";
            Image image=LoadImage(path.c_str());
            if(image.width!=12*256 || image.height!=4*256) {
                if(image.data) UnloadImage(image);
                return false;
            }
            frames[i]=LoadTextureFromImage(image);
            ImageFormat(&image,PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
            Color* pixels=static_cast<Color*>(image.data);
            for(int k=0;k<image.width*image.height;k++) pixels[k].r=pixels[k].g=pixels[k].b=255;
            white[i]=LoadTextureFromImage(image);
            UnloadImage(image);
            if(!frames[i].id || !white[i].id) return false;
        }
        return true;
    }
    void unload() {
        for(auto& t:frames) if(t.id) UnloadTexture(t);
        for(auto& t:white) if(t.id) UnloadTexture(t);
    }

    static float windup(bool bow) { return bow?.55f:.34f; }
    static Rectangle pose(bool bow,int facing,float idle,float distance,float attack,float death) {
        int row=0, col=int(std::fmod(idle,1.5f)*8);
        if(death>=0) {
            row=3;
            col=int(death*12/DeathTime);
        } else if(attack>=0) {
            row=2;
            // Frame 7 is the sword contact / bowstring release in both sheets.
            float strike=windup(bow);
            col=attack<strike?std::min(6,int(attack*7/strike)):7+int((attack-strike)*5/Recovery);
        } else if(distance>0) {
            row=1;
            col=int(std::fmod(distance,24.f)/2);
            if(bow) col=(12-col)%12; // Backpedal while facing the player.
        }
        return {256.f*std::min(11,col),256.f*row,facing<0?256.f:-256.f,256};
    }
};
