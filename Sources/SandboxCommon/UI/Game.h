#pragma once
#include "SandboxCommon/Games/Game.h"
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <cstdio>

namespace Eugenix::Sandbox::Range
{
    // Both runners supply cursor positions in logical window coordinates.
    struct Controls
    {
        Game game;
        vec2 aim{};
        bool wasPause{}, wasReset{}, wasFire{}, wasLooking{};

        void update(float dt, const bool* keys, vec2 cursor, vec2 size, float aspect, bool look, bool click)
        {
            const bool reset = keys[GLFW_KEY_R], pause = keys[GLFW_KEY_P], fire = keys[GLFW_KEY_SPACE];
            if (reset && !wasReset) game = {};
            else if (pause && !wasPause && !game.finished) game.paused = !game.paused;
            const vec2 pointer = (cursor / glm::max(size,vec2(1)) - .5f) * vec2{2,-2};
            const bool inside = glm::all(glm::lessThanEqual(glm::abs(pointer),vec2(1)));
            const vec2 turn = look && wasLooking ? (cursor-previous)*vec2(.003f,-.003f) : vec2{};
            previous = cursor;
            wasLooking = look;
            aim = look || !inside || fire ? vec2{} : pointer;
            game.update(dt, {float(keys[GLFW_KEY_D]-keys[GLFW_KEY_A]),float(keys[GLFW_KEY_W]-keys[GLFW_KEY_S])},
                        turn + dt*vec2{float(keys[GLFW_KEY_RIGHT]-keys[GLFW_KEY_LEFT]),
                                       float(keys[GLFW_KEY_UP]-keys[GLFW_KEY_DOWN])});
            if (!reset && !pause && ((click && inside) || (fire && !wasFire)))
                game.fire(game.ray(aim,aspect));
            wasReset = reset;
            wasPause = pause;
            wasFire = fire;
        }

        void hud() const
        {
            if (!ImGui::GetIO().WantCaptureMouse && !game.paused && !game.finished)
                ImGui::SetMouseCursor(ImGuiMouseCursor_None);
            auto* d = ImGui::GetBackgroundDrawList();
            const auto size = ImGui::GetIO().DisplaySize;
            const float cx = size.x*.5f, cy = size.y*.5f;
            constexpr auto ink = IM_COL32(10,21,30,225), white = IM_COL32(237,246,247,255);
            constexpr auto mint = IM_COL32(83,241,207,255), amber = IM_COL32(255,154,70,255);
            const auto text = [&](float x,float y,float scale,ImU32 color,const char* str)
            {
                const float w = ImGui::CalcTextSize(str).x*scale;
                d->AddText(ImGui::GetFont(), ImGui::GetFontSize()*scale, {x-w*.5f,y},color,str);
            };
            char line[120];
            d->AddRectFilled({cx-225,18},{cx+225,78},ink,8);
            d->AddRectFilled({cx-222,27},{cx-219,69},mint,2);
            text(cx-150,26,.85f,mint,"PULSE  /  85");
            std::snprintf(line,sizeof(line),"WAVE   %d / %d",game.wave,waves);
            text(cx-150,46,1.05f,white,line);
            const int done = game.hits-(game.wave-1)*lanes;
            for (int i=0;i<lanes;++i)
            {
                const float x = cx-57+24*i;
                d->AddRectFilled({x,33},{x+18,39},i<done?mint:amber,2);
            }
            std::snprintf(line,sizeof(line),"%02d / %d   %05.1fs",game.hits,lanes*waves,game.elapsed);
            text(cx,48,.95f,white,line);
            std::snprintf(line,sizeof(line),"%04d",game.score);
            text(cx+149,24,1.35f,white,line);
            std::snprintf(line,sizeof(line),"ACCURACY  %d%%",game.shots ? 100*game.hits/game.shots : 0);
            text(cx+149,51,.83f,mint,line);
            if (game.paused || game.finished)
            {
                d->AddRectFilled({cx-180,cy-59},{cx+180,cy+59},ink,10);
                text(cx,cy-39,1.5f,mint,game.finished ? "RANGE CLEAR" : "PAUSED");
                text(cx,cy+10,1,white,game.finished ? "R   Play again" : "P   Resume      R   Restart");
                return;
            }
            const float x = cx*(1+aim.x), y = cy*(1-aim.y);
            const bool hit = game.feedback>0 && game.lastHit;
            const auto color = hit ? mint : white;
            d->AddCircle({x,y},10,IM_COL32(8,15,23,160),32,3);
            d->AddCircle({x,y},10,color,32,1.4f);
            d->AddCircleFilled({x,y},1.6f,color);
            if (hit) text(x,y-38,1.1f,mint,game.bullseye ? "+150" : "+100");
            if (size.x > 660)
            {
                d->AddRectFilled({cx-317,size.y-52},{cx+317,size.y-16},ink,6);
                text(cx,size.y-43,.95f,white,"LMB  Shoot     RMB  Look     WASD  Move     P  Pause     R  Restart");
            }
        }
      private:
        vec2 previous{};
    };
} // namespace Eugenix::Sandbox::Range
