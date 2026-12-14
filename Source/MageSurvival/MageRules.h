#pragma once

// Simulation in centimetres and seconds. Used by the game and by Tests/rules.cpp.
namespace MageRules
{
    inline constexpr float WalkRate = 2.4f;
    inline constexpr float CastRate = 1.8f;
    inline constexpr float SwingRate = 1.35f;
    inline constexpr float BlastRadius = 380.f;
    inline constexpr float StunDuration = 1.05f;
    inline constexpr float Reach = 132.f;
    inline constexpr float WalkSpeed = 96.f;
    inline constexpr float RunSpeed = 310.f;
    inline constexpr float HitDamage = 25.f;

    // FBX frames are indexed from 0. See Tests/check_fbx.py for hand trajectories.
    inline constexpr float ReleaseAt = 29.f / (30.f * CastRate);
    inline constexpr float CastLength = 69.f / (30.f * CastRate);
    inline constexpr float ClawOn = 28.5f / (30.f * SwingRate);
    inline constexpr float ClawOff = 35.5f / (30.f * SwingRate);
    inline constexpr float SwingLength = 75.f / (30.f * SwingRate);
    inline constexpr float HeroFall = 106.f / 30.f;
    inline constexpr float ZombieFall = 84.f / 30.f;

    // Prefer a few seconds of approach. At the edges of the courtyard the
    // only visible portal may be closer than the normal spawn distance.
    inline int SpawnPriority(float Distance, float WakeRadius)
    {
        if (Distance < 420.f) return -1;
        if (Distance > WakeRadius) return 0;
        return Distance >= 850.f ? 2 : 1;
    }

    enum class Pose : unsigned char { Idle, Forward, Back, Left, Right, Run, Attack, Stunned, Dead };
    inline Pose Travel(float Forward, float Right)
    {
        if (Forward * Forward + Right * Right < 25.f) return Pose::Idle;
        if (Forward * Forward >= Right * Right) return Forward >= 0.f ? Pose::Forward : Pose::Back;
        return Right > 0.f ? Pose::Right : Pose::Left;
    }

    struct Cast
    {
        float Elapsed = 0.f;
        bool Active = false;
        bool Released = false;

        bool Begin()
        {
            if (Active) return false;
            Active = true;
            Released = false;
            Elapsed = 0.f;
            return true;
        }

        bool Tick(float Seconds)
        {
            if (!Active) return false;
            Elapsed += Seconds;
            const bool Fire = !Released && Elapsed >= ReleaseAt;
            if (Fire) Released = true;
            if (Elapsed >= CastLength) Active = false;
            return Fire;
        }
    };

    struct Enemy
    {
        float HP = 100.f;
        Pose State = Pose::Idle;
        float Elapsed = 0.f;
        bool Enraged = false;
        bool Struck = false;

        bool Alive() const { return State != Pose::Dead; }
        bool CanHit() const
        {
            return State == Pose::Attack && !Struck && Elapsed >= ClawOn && Elapsed < ClawOff;
        }
        bool HitOnce()
        {
            if (!CanHit()) return false;
            Struck = true;
            return true;
        }

        void Change(Pose Next)
        {
            State = Next;
            Elapsed = 0.f;
            Struck = false;
        }

        // Splash can never take the last hit point, even on repeated blasts.
        bool Impact(bool Direct, float Distance)
        {
            if (!Alive()) return false;
            if (Direct)
            {
                HP = 0.f;
                Change(Pose::Dead);
                return true;
            }
            if (Distance >= BlastRadius) return false;
            const float Fraction = Distance <= 0.f ? 1.f : 1.f - Distance / BlastRadius;
            HP -= 70.f * Fraction;
            if (HP < 1.f) HP = 1.f;
            Enraged = true;
            Change(Pose::Stunned);
            return true;
        }

        void Tick(float Seconds, float Distance, float WakeRadius, bool ClearStrike)
        {
            if (!Alive()) return;
            Elapsed += Seconds;
            if (State == Pose::Stunned && Elapsed < StunDuration) return;
            if (State == Pose::Attack)
            {
                if (Elapsed < SwingLength) return;
                // Exit attack for a short recovery, so re-entering restarts HitRight.
                Change(Enraged ? Pose::Run : Pose::Forward);
                return;
            }
            if (State == Pose::Idle && Distance > WakeRadius) return;
            if (Distance <= Reach && ClearStrike && Elapsed >= 0.22f)
            {
                Change(Pose::Attack);
                return;
            }
            const Pose Move = Enraged ? Pose::Run : Pose::Forward;
            if (State != Move) Change(Move);
        }
    };
}
