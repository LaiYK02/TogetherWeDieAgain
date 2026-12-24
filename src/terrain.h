#pragma once
// What a hero needs to know about the ground. The defaults are the flat pier of main.cpp;
// hero_play.cpp replaces them while a level from the editor is played. A hero that asks terrain()
// instead of using fixed heights works in both (levelHeroes in hero_play.cpp lists those that do).
#include "character.h"

struct Terrain {
    virtual ~Terrain() = default;
    virtual bool onGround(const Player& p) const { return p.position.y >= 242; }
    virtual float floorBelow(Vector2 /*from*/) const { return 264; }            // Surface under this point
    virtual float reach(Vector2 /*from*/, float x) const { return std::max(17.f, std::min(x, 623.f)); }  // How far a body gets toward x
    virtual float clearDistance(Vector2 /*from*/, int /*dir*/, float distance) const { return distance; }   // Until a wall
    virtual bool solid(Vector2 /*point*/) const { return false; }
    // To the next wall or the end of the world
    virtual float edgeDistance(Vector2 from, int dir) const { return std::max(0.f, dir > 0 ? 640 - from.x : from.x); }
    // Shortens a flight that ends in the ground or a wall; true when it did
    virtual bool hitsGround(Vector2 from, Vector2& to) const {
        if (to.y < 264) return false;
        to = {from.x + (to.x - from.x)*((264 - from.y)/(to.y - from.y)), 264};
        return true;
    }
    virtual bool outside(Vector2 p) const { return p.x < 0 || p.x > 640 || p.y < 0 || p.y > 264; }   // A shot ends here
    virtual float flightTop() const { return 140; }     // Highest centre of a flying hero
    virtual Rectangle view() const { return {0, 0, 640, 360}; }                 // Visible part of the world
    // Enemy only has an x; its centre is at this height
    virtual float enemyY(size_t /*enemy*/) const { return 242; }
    // At most height above or below, and no wall in between. Always true on the pier.
    virtual bool canHit(Vector2 /*from*/, size_t /*enemy*/, float /*height*/) const { return true; }
    virtual bool inView(size_t /*enemy*/) const { return true; }    // For skills that hit the whole screen
    // Where the player was before the shared movement of this frame; own = where the hero left them
    virtual float previousX(float own) const { return own; }
    virtual float previousY(float own) const { return own; }
    virtual bool caughtOnEdge() const { return false; }     // Stands although floorBelow() is deeper
    virtual void cancelJump(Player& p) { p.position.y = 242; p.verticalSpeed = 0; }     // Back on the ground
    virtual void glide(Player&) {}              // Does not fall in this frame
};
inline Terrain*& levelTerrain() { static Terrain* current = nullptr; return current; }   // nullptr = the pier
inline Terrain& terrain() { static Terrain pier; return levelTerrain() ? *levelTerrain() : pier; }
