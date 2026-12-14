#include "MageRules.h"

#include <cassert>
#include <cmath>
#include <iostream>

using namespace MageRules;

static void TestCasts(float Step)
{
    Cast Spell;
    assert(!Spell.Tick(1.f));
    for (int I = 0; I < 3; ++I)
    {
        assert(Spell.Begin());
        assert(!Spell.Begin());
        int Shots = 0;
        while (Spell.Active)
        {
            if (Spell.Tick(Step))
            {
                ++Shots;
                assert(Spell.Elapsed >= ReleaseAt && Spell.Elapsed < ReleaseAt + Step + 0.0001f);
            }
            if (Spell.Elapsed < CastLength) assert(!Spell.Begin());
        }
        assert(Shots == 1 && !Spell.Tick(1.f));
    }
}

static void TestCombat(float Step)
{
    Enemy Zombie;
    Zombie.Tick(4.f, 1700.f, 1500.f, false);
    assert(Zombie.State == Pose::Idle);
    Zombie.Tick(Step, 1700.f, 1800.f, false);
    assert(Zombie.State == Pose::Forward);
    Zombie.Tick(2.f, 110.f, 1800.f, false);
    assert(Zombie.State == Pose::Forward && !Zombie.HitOnce());
    Zombie.Tick(Step, 110.f, 1800.f, true);
    assert(Zombie.State == Pose::Attack && !Zombie.HitOnce());

    for (int Swing = 0; Swing < 2; ++Swing)
    {
        int Hits = 0;
        while (Zombie.State == Pose::Attack)
        {
            Zombie.Tick(Step, 110.f, 1800.f, true);
            if (Zombie.HitOnce())
            {
                ++Hits;
                assert(Zombie.Elapsed >= ClawOn && Zombie.Elapsed < ClawOff);
                assert(!Zombie.HitOnce());
            }
        }
        assert(Hits == 1);
        Zombie.Tick(.30f, 110.f, 1800.f, true);
        assert(Zombie.State == Pose::Attack);
    }
    Zombie.Tick(ClawOff + .01f, 110.f, 1800.f, true);
    assert(!Zombie.HitOnce()); // missed swing
    assert(Zombie.Impact(false, BlastRadius/2.f));
    assert(Zombie.State == Pose::Stunned && Zombie.HP == 65.f);
    Zombie.Tick(StunDuration - 0.01f, 3500.f, 100.f, false);
    assert(Zombie.State == Pose::Stunned);
    Zombie.Tick(.02f, 3500.f, 100.f, false);
    assert(Zombie.State == Pose::Run);
    Zombie.Tick(.4f, 120.f, 100.f, true);
    Zombie.Tick(ClawOn + .01f, 120.f, 100.f, true);
    assert(Zombie.CanHit());
    assert(Zombie.Impact(true, 0.f));
    Zombie.Tick(5.f, 100.f, 2000.f, true);
    assert(!Zombie.HitOnce() && !Zombie.Alive() && Zombie.HP == 0.f);
    assert(!Zombie.Impact(false, 0.f) && !Zombie.Impact(true, 0.f));
}

int main()
{
    assert(Travel(0,0) == Pose::Idle && Travel(350,0) == Pose::Forward);
    assert(Travel(-268,0) == Pose::Back && Travel(0,-350) == Pose::Left);
    assert(Travel(20,300) == Pose::Right);
    for (int FPS : {15, 24, 30, 60, 120})
    {
        TestCasts(1.f/FPS);
        TestCombat(1.f/FPS);
    }
    float Previous = 0.f;
    for (int D = 0; D < static_cast<int>(BlastRadius); ++D)
    {
        Enemy Z;
        assert(Z.Impact(false, D) && Z.HP > Previous);
        Previous = Z.HP;
        for (int N = 0; N < 5; ++N) assert(Z.Impact(false, 0.f));
        assert(Z.Alive() && Z.HP == 1.f);
    }
    Enemy Outside;
    assert(!Outside.Impact(false, BlastRadius));
    assert(Outside.HP == 100 && !Outside.Enraged && Outside.State == Pose::Idle);
    std::cout << "PASS: poses, cast and attack at 5 frame rates, stun, pursuit, lethality, blast falloff\n";
}
