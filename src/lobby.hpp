// Online with addon cars. If somebody drives a car you don't have, your game waits for it to load forever. So every
// game with this plugin tells the lobby which addon cars it has, and you can only drive one there once everybody has
// it. We send them as attributes of the player. The game's servers pass those on, and games without the plugin ignore
// them. Your car's build goes the same way (carbuild.hpp).
#pragma once

#include "common.hpp"

constexpr u32 kLobbyAttributes = 10;   // in one message
struct LobbyMessage {
    u32 type, sender, request;
    struct {
        char value[32];
        u32 kind;
        char name[16];
    } attributes[kLobbyAttributes];
    u32 count, player;
};
static_assert(sizeof(LobbyMessage) == 540);

// the game's own functions
struct LobbyCalls {
    bool(__fastcall* send)(u32* request, void*, const LobbyMessage* message, u32 size, void* done, void* context);   // 0x4C59D0
    int(__fastcall* poll)(u32* request, void*);                                                                      // 0x4C4B30
    int(__fastcall* reset)(u32* request, void*);                                                                     // 0x4C2870
    u32* nextRequest;      // 0x1105060
    void* attributeTable;  // 0xFA7518: what a player's list of attributes starts with
};
extern LobbyCalls Lobby;

void StartLobby(const std::set<u32>& cars);
// what to tell the lobby about your car. You can call it any time
void SetLobbyBuild(const std::string& text);

// Runs every frame. session is the online manager's (null without one), and player is the number of the one on this
// PC.
void UpdateLobby(u8* session, u32 player);

bool InLobby(const u8* session);
bool LobbyHas(const u8* session, u32 player, u32 car);   // whether everybody else there has the car
// what a player's game said about their car, empty if it didn't
std::string LobbyBuild(const u8* session, u32 player);
enum class Told { No, Yes, GaveUp };   // whether the lobby took everything we have to say
Told LobbyTold();
bool LobbySettles();   // somebody just joined, and we might not know what they have yet
