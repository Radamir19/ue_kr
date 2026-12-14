"""Compile the actual 2D route planner without UE. Requires a C++17 compiler."""

import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / 'Source/MageSurvival/RitualArena.cpp').read_text(encoding='utf-8')
PLANNER = SOURCE[SOURCE.index('#include <algorithm>'):SOURCE.index('ARitualArena::ARitualArena()')]

CHECKS = r"""
#include <cassert>
#include <iostream>
#include "MageRules.h"
#include <iterator>

using namespace RitualLayout;

// Independent circle vs. rectangle check with the in-game capsule radius.
bool Free(FPoint P)
{
    if (std::abs(P.X) + 36 > HalfX || std::abs(P.Y) + 36 > HalfY) return false;
    for (const FCover& Wall : Cover)
    {
        const double X = std::max(0., std::abs(P.X - Wall.X) - Wall.HalfWidth);
        const double Y = std::max(0., std::abs(P.Y - Wall.Y) - Wall.HalfDepth);
        if (X * X + Y * Y < 36 * 36) return false;
    }
    return true;
}

int main()
{
    FPaths Graph;
    constexpr FPoint Hero = {0, 0};
    assert(Free(Hero) && Clear({-500, 0}, {1200, 0}));
    assert(std::size(Spawns) >= 18);
    assert(!Clear({-1870, 90}, Hero));
    int Paths = 0, Detours = 0;
    auto CheckPath = [&](FPoint A, FPoint B)
    {
        assert(Free(A) && Free(B));
        ++Paths;
        if (!Clear(A, B)) ++Detours;
        for (int Hop = 0; Hop < NumCorners; ++Hop)
        {
            FPoint Next = Graph.Next(A, B);
            const int Steps = 1 + static_cast<int>(Distance(A, Next) / 5);
            for (int Step = 1; Step <= Steps; ++Step)
            {
                const double T = double(Step) / Steps;
                assert(Free({A.X + T * (Next.X - A.X), A.Y + T * (Next.Y - A.Y)}));
            }
            if (Distance(Next, B) <= 8) return;
            A = Next;
        }
        assert(false && "Route failed to reach target");
    };

    for (size_t I = 0; I < std::size(Spawns); ++I)
    {
        const double Radius = Distance(Spawns[I], Hero);
        if (I == 0) assert(Radius >= 1000 && Radius <= 1200);
        else if (I < 3) assert(Radius >= 1300 && Radius <= 1600);
        else assert(Radius >= 1700 && Radius <= 3200);
        CheckPath(Spawns[I], Hero);
        for (size_t J = 0; J < std::size(Spawns); ++J)
        {
            if (I == J) continue;
            assert(Distance(Spawns[I], Spawns[J]) > 72);
            CheckPath(Spawns[I], Spawns[J]);
        }
    }
    for (double X = -3100; X <= 3100; X += 100)
        for (double Y = -2700; Y <= 2700; Y += 100)
            if (Free({X, Y})) CheckPath({X, Y}, Hero);

    // Every playable position must have a spawn in the default wake radius.
    // Includes the corner at (2450, -2700) where only the closer tier works.
    int Positions = 0;
    for (double X = -3160; X <= 3160; X += 10)
        for (double Y = -2760; Y <= 2760; Y += 10)
        {
            FPoint Player{X, Y};
            if (!Free(Player)) continue;
            bool Found = false;
            for (FPoint Spawn : Spawns)
                if (MageRules::SpawnPriority(Distance(Player, Spawn), 1550.f) > 0)
                {
                    Found = true;
                    break;
                }
            assert(Found);
            ++Positions;
        }
    std::cout << "Spawn reachability PASS at " << Positions << " positions.\n";
    assert(Detours > 0);
    std::cout << "Arena PASS: " << std::size(Spawns) << " spawns, " << Paths
              << " paths including " << Detours << " detours.\n";
}
"""

with tempfile.TemporaryDirectory() as work:
    src = Path(work) / 'routes.cpp'
    exe = Path(work) / 'routes'
    src.write_text(PLANNER + CHECKS, encoding='utf-8')
    subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', '-O2', '-I', str(ROOT / 'Source/MageSurvival'), str(src), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
