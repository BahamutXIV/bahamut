#include "ai/trust/trust_brain.h"
#include "ai/trust/trust_formation.h"

#include "ai/trust/trust_encounter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <tuple>

namespace bahamut::map::trust
{

namespace
{

constexpr double kPi = std::numbers::pi;

// Behavior constants.
constexpr double        kHealThresholdCombat  = 60.0;
constexpr double        kHealThresholdIdle    = 80.0;
constexpr double        kHealBigPercent       = 40.0;
constexpr std::size_t   kCuragaMinPatients    = 2U;
constexpr int           kCureMpReserveCasts   = 2;
constexpr double        kAoeMargin            = 1.0; // members drift during a cast
constexpr std::uint64_t kProtectGatherMillis  = 15000U;
constexpr double        kHealerEnmityHoldPct  = 60.0;
constexpr std::size_t   kBenedictionPatients  = 3U;
constexpr double        kBenedictionHpPercent = 40.0;
constexpr double        kHolySuccorCritical   = 30.0;
constexpr double        kCasterMaxStandRange  = 18.0;
constexpr double        kDefaultSpellRange    = 20.0;
constexpr double        kCasterLowMpPercent   = 25.0;
constexpr double        kCasterEnmityHoldPct  = 90.0;
constexpr double        kArcMinStandRange     = 9.0;
constexpr double        kArcMaxStandRange     = 14.0;
constexpr double        kRetreatExtra         = 2.0;
constexpr std::uint64_t kKiteCooldownMillis   = 10000U;
constexpr std::uint64_t kKiteContinueMillis   = 3000U; // a started retreat is followed for this long
constexpr double        kSongCircle           = 8.0;
constexpr double        kSongReach            = 6.5;
constexpr double        kBystanderMargin      = 1.0;
constexpr std::uint16_t kWeaponSkillTp        = 1000U;
constexpr double        kPlayerBodyRadius     = 0.3; // matches the runtime's body radius for player models
constexpr double        kMeleeStopGap         = 0.5; // surface gap a chasing melee trust stops at
constexpr double        kMeleeSettleSlack     = 1.0; // hold position while inside stop distance + this
constexpr double        kMeleeBand            = 2.5;
constexpr double        kMeleeArcStep         = 80.0 * kPi / 180.0;
constexpr double        kMeleeSlotTolerance   = 0.6;
constexpr std::size_t   kMeleeCandidates      = 24U; // angles 15 degrees apart around the target
constexpr double        kMeleeKeepFraction    = 0.7;
constexpr double        kMeleeKeepMax         = 100.0 * kPi / 180.0;
constexpr double        kMeleeTravelWeight    = 0.25; // score lost per radian walked round the target
constexpr double        kMeleeFrontHalfArc    = 50.0 * kPi / 180.0;
constexpr double        kMeleeFrontPenalty    = 0.6;
constexpr double        kPositionalBonus      = 1.0;
constexpr double        kMeleeTakenReach      = 1.5; // an ally this far past the band edge still holds an angle
constexpr double        kStandTolerance       = 0.5;
constexpr double        kIdleRunDistance      = 6.0;
constexpr double        kCatchUpDistance      = 3.0; // behind a moving leader's trail slot
constexpr std::uint8_t  kMoveWalk             = 1U;
constexpr std::uint8_t  kMoveRun              = 2U;
constexpr std::uint8_t  kMoveActive           = 3U;
constexpr double        kFollowArrive         = 0.3;
constexpr double        kFollowBackBase       = 2.3;
constexpr double        kFollowBackPerRank    = 1.2;
constexpr std::uint8_t  kFlankSides           = 2U | 8U; // right and left
constexpr std::uint8_t  kRearSide             = 4U;
constexpr double        kEncounterArrive      = 0.3;  // stop ring for encounter and dodge goals
constexpr double        kGatherArrive         = 0.75; // gather: closer than this to the spot is arrived

// Idle arc slots around the leader: angle from its facing, and radius.
constexpr std::array<double, 7> kIdleAngles{
    105.0 * kPi / 180.0,
    -105.0 * kPi / 180.0,
    145.0 * kPi / 180.0,
    -145.0 * kPi / 180.0,
    kPi,
    160.0 * kPi / 180.0,
    -160.0 * kPi / 180.0,
};
constexpr std::array<double, 7> kIdleRadii{ 2.3, 2.3, 2.7, 2.7, 3.1, 4.4, 4.4 };

// Action ids.
constexpr std::uint32_t kSpellCure           = 27346U;
constexpr std::uint32_t kSpellCura           = 27347U;
constexpr std::uint32_t kSpellCuraga         = 27348U;
constexpr std::uint32_t kSpellRaise          = 27349U;
constexpr std::uint32_t kSpellStoneskin      = 27350U;
constexpr std::uint32_t kSpellProtect        = 27351U;
constexpr std::uint32_t kSpellRegen          = 27358U;
constexpr std::uint32_t kSpellHolySuccor     = 27149U;
constexpr std::uint32_t kSpellFreeze         = 27319U;
constexpr std::uint32_t kSpellBallad         = 27237U;
constexpr std::uint32_t kSpellPaeon          = 27238U;
constexpr std::uint32_t kSpellMinuet         = 27239U;
constexpr std::uint32_t kAbFlash             = 27145U;
constexpr std::uint32_t kAbProvoke           = 27180U;
constexpr std::uint32_t kAbRampart           = 27142U;
constexpr std::uint32_t kAbSentinel          = 27140U;
constexpr std::uint32_t kAbAegisBoon         = 27141U;
constexpr std::uint32_t kAbOutmaneuver       = 27144U;
constexpr std::uint32_t kAbForesight         = 27181U;
constexpr std::uint32_t kAbBloodbath         = 27182U;
constexpr std::uint32_t kAbBerserk           = 27183U;
constexpr std::uint32_t kAbRampage           = 27184U;
constexpr std::uint32_t kAbDivineVeil        = 27147U;
constexpr std::uint32_t kAbHallowedGround    = 27148U;
constexpr std::uint32_t kAbVengeance         = 27186U;
constexpr std::uint32_t kAbAntagonize        = 27187U;
constexpr std::uint32_t kAbMightyStrikes     = 27189U;
constexpr std::uint32_t kAbSecondWind        = 27100U;
constexpr std::uint32_t kAbBlindside         = 27101U;
constexpr std::uint32_t kAbFeatherfoot       = 27103U;
constexpr std::uint32_t kAbFistsOfFire       = 27104U;
constexpr std::uint32_t kAbFistsOfEarth      = 27105U;
constexpr std::uint32_t kAbHundredFists      = 27106U;
constexpr std::uint32_t kAbSpinningHeel      = 27107U;
constexpr std::uint32_t kAbShoulderTackle    = 27108U;
constexpr std::uint32_t kAbFistsOfWind       = 27109U;
constexpr std::uint32_t kAbLifeSurge         = 27262U;
constexpr std::uint32_t kAbDreadSpike        = 27263U;
constexpr std::uint32_t kAbBloodForBlood     = 27264U;
constexpr std::uint32_t kAbKeenFlurry        = 27265U;
constexpr std::uint32_t kAbPowerSurge        = 27261U;
constexpr std::uint32_t kAbInvigorate        = 27260U;
constexpr std::uint32_t kAbJump              = 27266U;
constexpr std::uint32_t kAbElusiveJump       = 27267U;
constexpr std::uint32_t kAbDragonfireDive    = 27268U;
constexpr std::uint32_t kAbHawksEye          = 27220U;
constexpr std::uint32_t kAbQuellingStrike    = 27221U;
constexpr std::uint32_t kAbChameleon         = 27223U;
constexpr std::uint32_t kAbBarrage           = 27224U;
constexpr std::uint32_t kAbRagingStrike      = 27225U;
constexpr std::uint32_t kAbBattleVoice       = 27227U;
constexpr std::uint32_t kAbLightShot         = 27259U;
constexpr std::uint32_t kAbDarkSeal          = 27300U;
constexpr std::uint32_t kAbExcruciate        = 27302U;
constexpr std::uint32_t kAbNecrogenesis      = 27303U;
constexpr std::uint32_t kAbParsimony         = 27304U;
constexpr std::uint32_t kAbConvert           = 27305U;
constexpr std::uint32_t kAbSacredPrism       = 27340U;
constexpr std::uint32_t kAbShroudOfSaints    = 27341U;
constexpr std::uint32_t kAbBlissfulMind      = 27343U;
constexpr std::uint32_t kAbBenediction       = 27345U;
constexpr std::uint32_t kStatusProtect       = 223129U;
constexpr std::uint32_t kStatusProtect2      = 223239U; // Enhanced Protect casts this instead
constexpr std::uint32_t kStatusStoneskin     = 223133U;
constexpr std::uint32_t kStatusRegen         = 223180U;
constexpr std::uint32_t kStatusFullyBlissful = 223242U;
constexpr std::uint32_t kStatusHundredFists  = 223244U;
constexpr std::uint32_t kStatusPowerSurge    = 223212U;
constexpr std::uint32_t kStatusBallad        = 223254U;
constexpr std::uint32_t kStatusPaeon         = 223255U;
constexpr std::uint32_t kStatusMinuet        = 223256U;
constexpr std::uint32_t kStatusSleep         = 228001U; // never cast as damage

struct EnmityCombo
{
    std::uint32_t followUp;
    std::uint32_t opener;
};

// Fast Blade -> Flat Blade and Heavy Swing -> Skull Sunder: the tanks' enmity combos.
constexpr std::array<EnmityCombo, 2> kTankEnmityCombos{ { { 27151U, 27150U }, { 27191U, 27190U } } };

constexpr int kScoreProc            = 10000;
constexpr int kScorePositional      = 200;
constexpr int kScoreOpensCombo      = 100;
constexpr int kScoreTankEnmityStart = 1000;

[[nodiscard]] bool Contains(const std::vector<std::uint32_t>& ids, std::uint32_t id) noexcept
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

[[nodiscard]] Vec3 PointAt(const Vec3& origin, double angle, double radius) noexcept
{
    return Vec3{ origin.x + std::sin(angle) * radius, origin.y, origin.z + std::cos(angle) * radius };
}

[[nodiscard]] double AngleDifference(double a, double b) noexcept
{
    return std::remainder(a - b, 2.0 * kPi);
}

class Brain
{
public:
    Brain(const View& view, Memory& memory, const CanUse& canUse, const Terrain& terrain)
    : v_(view)
    , m_(memory)
    , canUse_(canUse)
    , terrain_(terrain)
    , self_(view.self)
    , leader_(view.leader)
    {
        BuildMemberList();
    }

    Intent Run()
    {
        const Intent intent = Decide();
        // Hold rather than walk back into a telegraph just dodged.
        if (!dodging_ && intent.kind != IntentKind::Warp)
        {
            KeepGoalClearOfHazards();
        }
        return intent;
    }

private:
    Intent Decide()
    {
        m_.nextThinkMillis = v_.nowMillis + kThinkIntervalMillis;
        m_.goal.reset();
        RebaseClock();
        PruneBlacklist();
        hazards_ = ActiveHazards(v_.hazards, v_.nowMillis);

        if (self_.ko)
        {
            return ThinkKo();
        }
        m_.koSinceMillis   = 0U;
        m_.raiseSeenMillis = 0U;

        NoteEngageFailure();
        LatchControlPoints();

        if (!leader_.available)
        {
            return self_.engaged ? Disengage() : Intent{};
        }
        // A telegraph over the trust wins over every other goal.
        if (TryDodgeHazards())
        {
            dodging_ = true;
            return intent_;
        }
        if (!(v_.encounter.active && v_.encounter.gathering))
        {
            m_.gatherSinceMillis = 0U;
        }
        if (v_.encounter.active && v_.encounter.gathering)
        {
            if (const std::optional<Intent> gather = ThinkGather())
            {
                return *gather;
            }
        }
        // A dead leader stops the fight; a healer still raises out of combat.
        if (leader_.ko)
        {
            if (self_.engaged)
            {
                return Disengage();
            }
            if (!v_.casting && TryOutOfCombatSupport())
            {
                return FinishThink();
            }
            return intent_;
        }

        const double leaderDistance = HorizontalDistance(self_.position, leader_.position);
        if (m_.order.kind == OrderKind::Heel && leaderDistance <= kHeelRelease)
        {
            m_.order = Order{};
        }
        if (leaderDistance > kWarpDistance && !HoldsPost())
        {
            if (self_.engaged)
            {
                return Disengage();
            }
            m_.goal = FollowGoal();
            return Intent{ IntentKind::Warp, 0U, 0U };
        }

        return self_.engaged ? ThinkInCombat() : ThinkOutOfCombat();
    }

    const View&       v_;
    Memory&           m_;
    const CanUse&     canUse_;
    const Terrain&    terrain_;
    const MemberView& self_;
    const MemberView& leader_;

    std::vector<const MemberView*> members_; // every party member, self and leader included
    Intent                         intent_;
    bool                           goalSet_    = false;
    const ActionInfo*              usedAction_ = nullptr;
    std::uint32_t                  usedTarget_ = 0U;
    std::vector<Hazard>            hazards_;             // the view's hazards that have not resolved yet
    std::uint32_t                  gatedBossId_ = 0U;    // the boss the damage gate keeps this trust off
    bool                           dodging_     = false; // this think's goal is a hazard dodge

    void BuildMemberList()
    {
        for (const MemberView& member : v_.party)
        {
            if (member.actorId == self_.actorId)
            {
                members_.push_back(&self_);
            }
            else if (member.actorId == leader_.actorId)
            {
                members_.push_back(&leader_);
            }
            else
            {
                members_.push_back(&member);
            }
        }
    }

    [[nodiscard]] const ActionInfo* Find(std::uint32_t id) const noexcept
    {
        for (const ActionInfo& action : v_.actions)
        {
            if (action.id == id)
            {
                return &action;
            }
        }
        return nullptr;
    }

    [[nodiscard]] std::vector<const ActionInfo*> ActionsOfKind(ActionKind kind) const
    {
        std::vector<const ActionInfo*> result;
        for (const ActionInfo& action : v_.actions)
        {
            if (action.kind == kind)
            {
                result.push_back(&action);
            }
        }
        return result;
    }

    [[nodiscard]] const MobView* FindMob(std::uint32_t actorId) const noexcept
    {
        if (actorId == 0U)
        {
            return nullptr;
        }
        for (const MobView& mob : v_.mobs)
        {
            if (mob.actorId == actorId)
            {
                return &mob;
            }
        }
        return nullptr;
    }

    [[nodiscard]] const MemberView* FindMember(std::uint32_t actorId) const noexcept
    {
        if (actorId == 0U)
        {
            return nullptr;
        }
        for (const MemberView* member : members_)
        {
            if (member->actorId == actorId)
            {
                return member;
            }
        }
        return nullptr;
    }

    [[nodiscard]] static bool IsHealable(const MemberView& member) noexcept
    {
        return !member.ko && member.available;
    }

    [[nodiscard]] std::vector<const MemberView*> HealableMembers() const
    {
        std::vector<const MemberView*> result;
        for (const MemberView* member : members_)
        {
            if (IsHealable(*member))
            {
                result.push_back(member);
            }
        }
        return result;
    }

    [[nodiscard]] bool TankInParty() const
    {
        return std::any_of(members_.begin(), members_.end(), [this](const MemberView* member)
                           {
                               return member->actorId != self_.actorId && !member->ko && member->available && member->role == Role::Tank;
                           });
    }

    [[nodiscard]] bool LeaderEngaged() const noexcept
    {
        return leader_.engaged && !leader_.ko;
    }

    [[nodiscard]] bool LeaderInCombat() const
    {
        if (LeaderEngaged())
        {
            return true;
        }
        return std::any_of(v_.mobs.begin(), v_.mobs.end(), [this](const MobView& mob)
                           {
                               return FindMember(mob.targetActorId) != nullptr &&
                                      HorizontalDistance(mob.position, leader_.position) <= kAssistRange;
                           });
    }

    // Surface gap to a member, for comparing against action ranges.
    [[nodiscard]] double GapTo(const MemberView& member) const noexcept
    {
        return HorizontalDistance(self_.position, member.position) - 2.0 * kPlayerBodyRadius;
    }

    [[nodiscard]] bool HasMpAfter(const ActionInfo& action, int reserve) const noexcept
    {
        return static_cast<int>(self_.mp) - static_cast<int>(action.mpCost) >= reserve;
    }

    // Follow-ups the last combo action opens, while its window is open.
    [[nodiscard]] std::vector<std::uint32_t> LiveCombo() const
    {
        std::vector<std::uint32_t> combo;
        if (v_.comboFromActionId == 0U)
        {
            return combo;
        }
        if (const ActionInfo* last = Find(v_.comboFromActionId))
        {
            if (last->comboNext1 != 0U)
            {
                combo.push_back(last->comboNext1);
            }
            if (last->comboNext2 != 0U)
            {
                combo.push_back(last->comboNext2);
            }
        }
        return combo;
    }

    bool Use(const ActionInfo& action, std::uint32_t targetActorId)
    {
        if (Contains(v_.encounter.avoidedCommands, action.id) ||
            CastWouldBeCaught(hazards_, self_.position, v_.nowMillis, action.castMillis))
        {
            return false;
        }
        if (!canUse_(action.id, targetActorId))
        {
            return false;
        }
        intent_     = Intent{ IntentKind::UseAction, action.id, targetActorId };
        usedAction_ = &action;
        usedTarget_ = targetActorId;
        return true;
    }

    bool UseOnSelf(const ActionInfo& action)
    {
        return Use(action, self_.actorId);
    }

    bool UseAbility(const ActionInfo& action, const MobView& mob)
    {
        return Use(action, action.target == ActionTarget::Self ? self_.actorId : mob.actorId);
    }

    void SetGoal(const MoveGoal& goal)
    {
        m_.goal  = goal;
        goalSet_ = true;
    }

    [[nodiscard]] std::uint8_t TravelState() const noexcept
    {
        return self_.engaged ? kMoveActive : kMoveRun;
    }

    void Approach(const Vec3& point, double stopRing, std::uint32_t faceActorId = 0U)
    {
        SetGoal(MoveGoal{ point, stopRing, TravelState(), faceActorId });
    }

    void ApproachMember(const MemberView& member, double range)
    {
        Approach(member.position, std::max(1.0, range - 3.0));
    }

    [[nodiscard]] MoveGoal StandGoal(std::uint32_t faceActorId) const
    {
        return MoveGoal{ self_.position, kStandTolerance, kMoveWalk, faceActorId };
    }

    Intent Disengage()
    {
        m_.engagedTargetId = 0U;
        m_.hasMeleeSlot    = false;
        m_.meleeSettled    = false;
        m_.goal            = FollowGoal();
        return Intent{ IntentKind::Disengage, 0U, 0U };
    }

    Intent EngageIntent(const MobView& target)
    {
        m_.engagedTargetId = target.actorId;
        return Intent{ IntentKind::Engage, 0U, target.actorId };
    }

    // A clock that moved backwards would leave anchors in the future and underflow elapsed times.
    void RebaseClock()
    {
        for (std::uint64_t* anchor : { &m_.koSinceMillis, &m_.raiseSeenMillis, &m_.protectWaitSince, &m_.lastKiteMillis, &m_.lastScanMillis })
        {
            if (*anchor > v_.nowMillis)
            {
                *anchor = v_.nowMillis;
            }
        }
    }

    void PruneBlacklist()
    {
        for (auto it = m_.failedUntilMillis.begin(); it != m_.failedUntilMillis.end();)
        {
            if (it->second <= v_.nowMillis || it->second > v_.nowMillis + kEngageRetryMillis)
            {
                it = m_.failedUntilMillis.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    [[nodiscard]] bool FailedRecently(std::uint32_t mobId) const
    {
        const auto it = m_.failedUntilMillis.find(mobId);
        return it != m_.failedUntilMillis.end() && it->second > v_.nowMillis;
    }

    // An engage the runtime refused leaves the trust sheathed with the mob still alive: skip that mob for a while.
    void NoteEngageFailure()
    {
        if (self_.engaged || m_.engagedTargetId == 0U)
        {
            return;
        }
        const std::uint32_t failed = m_.engagedTargetId;
        m_.engagedTargetId         = 0U;
        if (FindMob(failed) != nullptr)
        {
            m_.failedUntilMillis[failed] = v_.nowMillis + kEngageRetryMillis;
        }
    }

    // ---- KO ----

    Intent ThinkKo()
    {
        m_.engagedTargetId = 0U;

        if (v_.raiseOffered)
        {
            if (m_.raiseSeenMillis == 0U)
            {
                m_.raiseSeenMillis = v_.nowMillis;
                return Intent{};
            }
            if (v_.nowMillis - m_.raiseSeenMillis >= kRaiseAcceptMillis)
            {
                m_.raiseSeenMillis = 0U;
                m_.koSinceMillis   = 0U;
                return Intent{ IntentKind::AcceptRaise, 0U, 0U };
            }
            return Intent{};
        }
        m_.raiseSeenMillis = 0U;

        // koSinceMillis is the time the leader has been safe: alive, out of combat and reachable.
        if (leader_.ko || !leader_.available || LeaderInCombat())
        {
            m_.koSinceMillis = 0U;
            return Intent{};
        }
        if (m_.koSinceMillis == 0U)
        {
            m_.koSinceMillis = v_.nowMillis;
            return Intent{};
        }
        if (v_.nowMillis - m_.koSinceMillis < kAutoRaiseMillis)
        {
            return Intent{};
        }
        m_.koSinceMillis = 0U;
        return Intent{ IntentKind::AutoRaise, 0U, 0U };
    }

    Intent ThinkOutOfCombat()
    {
        if (const MobView* threat = FindTarget(nullptr))
        {
            return EngageIntent(*threat);
        }
        if (v_.casting)
        {
            return Intent{};
        }
        if (TryOutOfCombatSupport())
        {
            return FinishThink();
        }
        if (!goalSet_)
        {
            const std::optional<MoveGoal> post = PostGoal();
            const std::optional<MoveGoal> hold = post.has_value() ? post : EncounterHoldGoal();
            m_.goal                            = hold.has_value() ? *hold : FollowGoal();
        }
        return intent_;
    }

    [[nodiscard]] bool TryOutOfCombatSupport()
    {
        if (self_.role != Role::Healer || v_.casting || v_.busy)
        {
            return false;
        }
        return TryRaise() || TryHeal(false) || TryBuff(0);
    }

    Intent ThinkInCombat()
    {
        const MobView* current = FindMob(self_.targetActorId);
        const MobView* want    = FindTarget(current);
        if (want == nullptr)
        {
            const Intent                  disengage = Disengage();
            const std::optional<MoveGoal> post      = PostGoal();
            if (const std::optional<MoveGoal> hold = post.has_value() ? post : EncounterHoldGoal())
            {
                m_.goal = *hold;
            }
            return disengage;
        }
        if (current == nullptr || want->actorId != current->actorId)
        {
            return EngageIntent(*want);
        }
        m_.engagedTargetId = current->actorId;

        TryCombatAction(*current);
        if (!goalSet_)
        {
            m_.goal = CombatGoal(*current);
        }
        return FinishThink();
    }

    Intent FinishThink()
    {
        if (!goalSet_ && usedAction_ != nullptr && usedAction_->castMillis > 0U)
        {
            m_.goal = StandGoal(usedTarget_);
        }
        return intent_;
    }

    bool TryCombatAction(const MobView& mob)
    {
        if (v_.casting || v_.busy)
        {
            return false;
        }
        switch (self_.role)
        {
            case Role::Healer:
                return CombatHealer(mob);
            case Role::Caster:
                return CombatCaster(mob);
            case Role::Ranged:
                return TrySong() || TryAbilities(mob) || TryWeaponSkill(mob) || TryLightShot(mob);
            case Role::Tank:
                return TryTankEnmity(mob) || TryAbilities(mob) || TryHolySuccor(mob) || TryWeaponSkill(mob);
            case Role::Melee:
            default:
                return TryAbilities(mob) || TryWeaponSkill(mob);
        }
    }

    bool CombatHealer(const MobView& mob)
    {
        if (TryBenediction() || TryHeal(true))
        {
            return true;
        }
        // Someone needs a heal that cannot be cast yet: no offense, wait for it.
        if (PartyNeedsHealing(kHealThresholdCombat))
        {
            return false;
        }
        const int reserve = CureReserve();
        if (TryBuff(reserve) || TryRegen(mob, reserve) || TryStoneskin(mob, reserve) || TryAbilities(mob))
        {
            return true;
        }
        // Heals are not optional, the healer's damage is: it stops well before it could pull.
        if (NearTopOfHate(mob, kHealerEnmityHoldPct))
        {
            return false;
        }
        return TrySpellOffense(mob, reserve);
    }

    bool CombatCaster(const MobView& mob)
    {
        if (TryAbilities(mob))
        {
            return true;
        }
        if (NearTopOfHate(mob, kCasterEnmityHoldPct))
        {
            return TryFreeze(mob);
        }
        return TrySpellOffense(mob, 0);
    }

    // ---- Target selection ----

    [[nodiscard]] bool IsCandidate(const MobView& mob) const
    {
        return !FailedRecently(mob.actorId) && mob.actorId != gatedBossId_;
    }

    [[nodiscard]] bool AttacksParty(const MobView& mob) const
    {
        return FindMember(mob.targetActorId) != nullptr;
    }

    [[nodiscard]] bool NearLeader(const MobView& mob) const noexcept
    {
        return HorizontalDistance(mob.position, leader_.position) <= kAssistRange;
    }

    [[nodiscard]] const MobView* LeaderTarget() const
    {
        if (!LeaderEngaged())
        {
            return nullptr;
        }
        const MobView* mob = FindMob(leader_.targetActorId);
        return mob != nullptr && IsCandidate(*mob) ? mob : nullptr;
    }

    // A mob near the leader hitting a party member who is not a tank (a tank already holds its own).
    // The current target is kept while it qualifies; a mob on the healer moves up.
    [[nodiscard]] const MobView* TankPickup(const MobView* current) const
    {
        const MobView* best      = nullptr;
        double         bestScore = 0.0;
        for (const MobView& mob : v_.mobs)
        {
            if (!NearLeader(mob) || !IsCandidate(mob))
            {
                continue;
            }
            const MemberView* victim = FindMember(mob.targetActorId);
            if (victim == nullptr || victim->actorId == self_.actorId || victim->role == Role::Tank)
            {
                continue;
            }
            double score = HorizontalDistance(self_.position, mob.position);
            if (current != nullptr && mob.actorId == current->actorId)
            {
                score -= 100.0;
            }
            if (victim->role == Role::Healer)
            {
                score -= 5.0;
            }
            if (best == nullptr || score < bestScore)
            {
                best      = &mob;
                bestScore = score;
            }
        }
        return best;
    }

    [[nodiscard]] const MobView* FindTarget(const MobView* current)
    {
        if (const std::optional<const MobView*> controlled = ControlledTarget(current))
        {
            return *controlled;
        }
        const bool tank = self_.role == Role::Tank;

        // Encounter: damage dealers swarm priority adds, and leave the boss alone until the tanks hold it.
        if (v_.encounter.active && !tank)
        {
            if (const MobView* add = PriorityTarget())
            {
                return add;
            }
            if (!BossGateOpen())
            {
                gatedBossId_ = v_.encounter.bossActorId;
                if (current != nullptr && current->actorId == gatedBossId_)
                {
                    current = nullptr;
                }
            }
        }

        if (!tank)
        {
            if (const MobView* assist = LeaderTarget())
            {
                return assist;
            }
        }

        // With the leader sheathed and walking off, nothing: the trust follows and a chaser comes along.
        if (!LeaderEngaged() && !v_.encounter.active && HorizontalDistance(self_.position, leader_.position) > kCombatLeash)
        {
            return nullptr;
        }

        if (tank)
        {
            if (const MobView* loose = TankPickup(current))
            {
                return loose;
            }
            if (current != nullptr && AttacksParty(*current))
            {
                return current;
            }
            if (const MobView* assist = LeaderTarget())
            {
                return assist;
            }
        }

        if (current != nullptr && AttacksParty(*current))
        {
            return current;
        }

        if (current == nullptr && v_.nowMillis < m_.lastScanMillis + kTargetScanMillis)
        {
            return EncounterBossFallback();
        }
        m_.lastScanMillis = v_.nowMillis;

        const MobView* best         = nullptr;
        double         bestDistance = 0.0;
        for (const MobView& mob : v_.mobs)
        {
            if (!NearLeader(mob) || !AttacksParty(mob) || !IsCandidate(mob))
            {
                continue;
            }
            const double distance = HorizontalDistance(self_.position, mob.position);
            if (best == nullptr || distance < bestDistance)
            {
                best         = &mob;
                bestDistance = distance;
            }
        }
        return best != nullptr ? best : EncounterBossFallback();
    }

    // ---- Owner orders and guard ----

    // The order's stay point and the guard post are the spot the trust stands on when it first thinks.
    void LatchControlPoints()
    {
        if (m_.order.kind == OrderKind::Stay && !m_.order.hasPoint)
        {
            m_.order.hasPoint = true;
            m_.order.point    = self_.position;
        }
        if (m_.guard.active && !m_.guard.hasPoint)
        {
            m_.guard.hasPoint = true;
            m_.guard.point    = self_.position;
        }
        m_.guard.radius = std::clamp(m_.guard.radius, 1.0, kGuardRadiusMax);
    }

    // A stay order or an active guard with no overriding order keeps the trust at its spot.
    [[nodiscard]] bool HoldsPost() const noexcept
    {
        return m_.order.kind == OrderKind::Stay || (m_.guard.active && m_.order.kind == OrderKind::None);
    }

    [[nodiscard]] bool GuardsNow() const noexcept
    {
        return m_.guard.active && m_.order.kind == OrderKind::None;
    }

    // The target an order or the guard dictates, or nullopt when normal target selection applies.
    // A null pointer inside means: fight nothing.
    [[nodiscard]] std::optional<const MobView*> ControlledTarget(const MobView* current)
    {
        switch (m_.order.kind)
        {
            case OrderKind::Attack:
            {
                const MobView* mob = FindMob(m_.order.targetActorId);
                if (mob != nullptr && !FailedRecently(mob->actorId))
                {
                    return mob;
                }
                m_.order = Order{}; // dead, out of reach or refused
                break;
            }
            case OrderKind::Heel:
            case OrderKind::Stay:
                return static_cast<const MobView*>(nullptr);
            case OrderKind::None:
                break;
        }
        if (!GuardsNow())
        {
            return std::nullopt;
        }
        const auto inPost = [this](const MobView& mob)
        {
            return IsCandidate(mob) && HorizontalDistance(mob.position, m_.guard.point) <= m_.guard.radius;
        };
        if (current != nullptr && inPost(*current))
        {
            return current;
        }
        const MobView* best         = nullptr;
        double         bestDistance = 0.0;
        for (const MobView& mob : v_.mobs)
        {
            const double distance = HorizontalDistance(mob.position, m_.guard.point);
            if (inPost(mob) && (best == nullptr || distance < bestDistance))
            {
                best         = &mob;
                bestDistance = distance;
            }
        }
        return best;
    }

    // Walk back to the held spot once it has drifted past the slack.
    [[nodiscard]] std::optional<MoveGoal> PostGoal() const
    {
        const bool   stay  = m_.order.kind == OrderKind::Stay;
        const Vec3&  point = stay ? m_.order.point : m_.guard.point;
        const double slack = stay ? kStayHold : kGuardSlack;
        if (!HoldsPost())
        {
            return std::nullopt;
        }
        if (HorizontalDistance(self_.position, point) > slack)
        {
            return MoveGoal{ point, 0.5, stay ? kMoveWalk : kMoveRun, 0U };
        }
        return StandGoal(0U);
    }

    // ---- Encounter ----

    // A tank's last resort in an encounter is the boss itself, so a party waiting on its tank gets pulled.
    [[nodiscard]] const MobView* EncounterBossFallback() const
    {
        if (!v_.encounter.active || self_.role != Role::Tank)
        {
            return nullptr;
        }
        const MobView* boss = BossMob();
        return boss != nullptr && IsCandidate(*boss) ? boss : nullptr;
    }

    [[nodiscard]] Arena ArenaOf() const
    {
        Arena arena;
        if (v_.encounter.active && v_.encounter.arenaRadius > 0.0)
        {
            arena.bounded = true;
            arena.center  = v_.encounter.arenaCenter;
            arena.radius  = v_.encounter.arenaRadius;
        }
        return arena;
    }

    [[nodiscard]] const MobView* BossMob() const
    {
        return FindMob(v_.encounter.bossActorId);
    }

    [[nodiscard]] Vec3 AvoidSpot(const Vec3& spot) const
    {
        return AvoidHazards(spot, self_.position, hazards_, ArenaOf(), terrain_);
    }

    void KeepGoalClearOfHazards()
    {
        if (hazards_.empty() || !m_.goal.has_value() || HazardsClearance(hazards_, m_.goal->point) >= kHazardMargin)
        {
            return;
        }
        m_.goal = StandGoal(m_.goal->faceActorId);
    }

    // Runs clear of a telegraph. True while dodging, or standing in one with nowhere to go.
    bool TryDodgeHazards()
    {
        if (hazards_.empty())
        {
            m_.dodgeDest.reset();
            return false;
        }
        const Vec3& position = self_.position;
        const bool  inside   = InsideHazard(hazards_, position);
        if (m_.dodgeDest.has_value() && HazardsClearance(hazards_, *m_.dodgeDest) < kKeepDodgeClearance)
        {
            m_.dodgeDest.reset(); // a new telegraph covers the escape point
        }
        if (!inside && !m_.dodgeDest.has_value())
        {
            return false;
        }
        if (!m_.dodgeDest.has_value())
        {
            m_.dodgeDest = FindSafePoint(position, PreferredSpot().value_or(position), hazards_, ArenaOf(), terrain_);
            if (!m_.dodgeDest.has_value())
            {
                return false;
            }
            m_.dodgeBestDistance   = HorizontalDistance(position, *m_.dodgeDest);
            m_.dodgeProgressMillis = v_.nowMillis;
        }
        const double toDest = HorizontalDistance(position, *m_.dodgeDest);
        if (toDest <= kEncounterArrive)
        {
            m_.dodgeDest.reset();
            return inside;
        }
        if (toDest < m_.dodgeBestDistance - kDodgeProgressStep || m_.dodgeProgressMillis > v_.nowMillis)
        {
            m_.dodgeBestDistance   = toDest;
            m_.dodgeProgressMillis = v_.nowMillis;
        }
        else if (v_.nowMillis - m_.dodgeProgressMillis >= kDodgeStallMillis)
        {
            m_.dodgeDest.reset(); // stuck on the way: the point may be unreachable
            return false;
        }
        // Moving drops a cast, which is intended.
        MoveGoal dodge{ *m_.dodgeDest, kEncounterArrive, kMoveRun, 0U };
        dodge.interruptsCast = true;
        SetGoal(dodge);
        return true;
    }

    // The add damage dealers fight: most hurt, then nearest the leader, then lowest id, so every trust
    // picks the same one.
    [[nodiscard]] const MobView* PriorityTarget() const
    {
        const MobView* best = nullptr;
        for (const MobView& mob : v_.mobs)
        {
            if (!Contains(v_.encounter.priorityTargets, mob.actorId) || !IsCandidate(mob))
            {
                continue;
            }
            if (best == nullptr)
            {
                best = &mob;
                continue;
            }
            const double distance     = std::round(HorizontalDistance(leader_.position, mob.position));
            const double bestDistance = std::round(HorizontalDistance(leader_.position, best->position));
            if (std::tie(mob.hpPercent, distance, mob.actorId) < std::tie(best->hpPercent, bestDistance, best->actorId))
            {
                best = &mob;
            }
        }
        return best;
    }

    // Damage dealers wait until a tank has held the boss on its ring for a while, so the tanks build enmity first.
    [[nodiscard]] bool BossGateOpen()
    {
        const MobView* boss = BossMob();
        if (boss == nullptr)
        {
            return true;
        }
        const MemberView* holder = FindMember(boss->targetActorId);
        const bool        tanked = holder != nullptr && holder->role == Role::Tank &&
                                   BossPlaced(v_.encounter.arenaCenter, v_.encounter.bossRing, boss->position);
        return UpdateBossGate(m_, v_.nowMillis, boss->actorId, tanked, v_.encounter.fightOn);
    }

    // The tank the boss attacks pulls and holds it; before it has the boss, the first tank trust.
    [[nodiscard]] bool IsMainTank(const MobView& boss) const
    {
        if (const MemberView* holder = FindMember(boss.targetActorId); holder != nullptr && holder->role == Role::Tank)
        {
            return holder->actorId == self_.actorId;
        }
        const MemberView* first = nullptr;
        for (const MemberView* member : members_)
        {
            const bool trust = member->isTrust || member->actorId == self_.actorId;
            if (trust && member->role == Role::Tank && !member->ko && member->available && (first == nullptr || member->actorId < first->actorId))
            {
                first = member;
            }
        }
        return first != nullptr && first->actorId == self_.actorId;
    }

    [[nodiscard]] Vec3 TankSpotFor(const MobView& boss)
    {
        TankSpotInput input;
        input.self                  = self_.position;
        input.center                = v_.encounter.arenaCenter;
        input.boss                  = boss.position;
        input.ring                  = v_.encounter.bossRing;
        input.holding               = boss.targetActorId == self_.actorId;
        input.main                  = IsMainTank(boss);
        input.slot                  = v_.summonRank;
        input.luring                = m_.luring;
        const TankSpotResult result = TankSpot(input);
        m_.luring                   = result.luring;
        return result.spot;
    }

    [[nodiscard]] bool SongToMelee() const
    {
        if (self_.role != Role::Ranged || Find(kSpellPaeon) == nullptr)
        {
            return false;
        }
        return std::any_of(members_.begin(), members_.end(), [this](const MemberView* member)
                           {
                               return member->actorId != self_.actorId && member->role == Role::Melee && !member->ko &&
                                      member->available && !member->HasStatus(kStatusPaeon);
                           });
    }

    [[nodiscard]] std::optional<Vec3> MeleeSongSpotNow() const
    {
        std::vector<Vec3> melee;
        for (const MemberView* member : members_)
        {
            if (member->actorId != self_.actorId && member->role == Role::Melee && !member->ko && member->available)
            {
                melee.push_back(member->position);
            }
        }
        return MeleeSongSpot(melee, self_.position.y);
    }

    // Where this trust's role wants it during the fight; nullopt leaves it to the normal chase (melee: their slot).
    [[nodiscard]] std::optional<Vec3> PreferredSpot()
    {
        const EncounterView& e = v_.encounter;
        if (!e.active)
        {
            return std::nullopt;
        }
        if (e.retreatRadius > 0.0)
        {
            return RetreatSpot(e.arenaCenter, self_.position, e.retreatRadius, v_.summonRank);
        }
        const MobView* boss = BossMob();
        switch (self_.role)
        {
            case Role::Tank:
                return boss != nullptr ? std::optional<Vec3>{ TankSpotFor(*boss) } : std::nullopt;
            case Role::Melee:
                return std::nullopt;
            case Role::Ranged:
                if (SongToMelee())
                {
                    if (const std::optional<Vec3> song = MeleeSongSpotNow())
                    {
                        return song;
                    }
                }
                [[fallthrough]];
            default:
                return StackSpot(e.arenaCenter, boss != nullptr ? &boss->position : nullptr, v_.summonRank, self_.position.y);
        }
    }

    // Combat movement in an encounter: tanks and the stack walk to their spot (clear of telegraphs) and
    // face the target. A target out of reach from the spot falls back to the normal chase.
    [[nodiscard]] std::optional<MoveGoal> EncounterCombatGoal(const MobView& target)
    {
        const MobView* boss = BossMob();
        if (self_.role == Role::Melee || (self_.role == Role::Tank && (boss == nullptr || target.actorId != boss->actorId)))
        {
            return std::nullopt;
        }
        const std::optional<Vec3> preferred = PreferredSpot();
        if (!preferred.has_value())
        {
            return std::nullopt;
        }
        const Vec3 spot = AvoidSpot(*preferred);
        if (self_.role != Role::Tank)
        {
            const double reach = self_.role == Role::Ranged ? kArcMaxStandRange : std::min(kCasterMaxStandRange, OffensiveSpellRange() - 2.0);
            if (HorizontalDistance(spot, target.position) > reach)
            {
                return std::nullopt;
            }
        }
        const double tolerance = self_.role == Role::Tank ? kTankSpotTolerance : kStackTolerance;
        if (HorizontalDistance(self_.position, spot) <= tolerance)
        {
            return StandGoal(target.actorId);
        }
        return MoveGoal{ spot, kEncounterArrive, kMoveActive, target.actorId };
    }

    // The fight is on and nothing can be hit (the boss vanished, or the damage dealers wait for the tanks):
    // hold instead of following the leader. Tanks stay put; melee wait with the stack until they may attack.
    [[nodiscard]] std::optional<MoveGoal> EncounterHoldGoal()
    {
        const EncounterView& e = v_.encounter;
        if (!e.active || !e.fightOn)
        {
            return std::nullopt;
        }
        std::optional<Vec3> spot;
        if (e.retreatRadius > 0.0)
        {
            spot = PreferredSpot();
        }
        else if (self_.role == Role::Melee)
        {
            const MobView* boss = BossMob();
            if (boss != nullptr && m_.openedBossId != boss->actorId)
            {
                spot = StackSpot(e.arenaCenter, &boss->position, v_.summonRank, self_.position.y);
            }
        }
        else if (self_.role != Role::Tank)
        {
            spot = PreferredSpot();
        }
        if (!spot.has_value() || HorizontalDistance(self_.position, *spot) <= kStackTolerance)
        {
            return StandGoal(0U);
        }
        return MoveGoal{ AvoidSpot(*spot), kEncounterArrive, kMoveRun, 0U };
    }

    // The healer the stack forms on: the first healer trust, alive.
    [[nodiscard]] const MemberView* GatherHealer() const
    {
        const MemberView* first = nullptr;
        for (const MemberView* member : members_)
        {
            const bool trust = member->isTrust || member->actorId == self_.actorId;
            if (trust && member->role == Role::Healer && !member->ko && member->available && (first == nullptr || member->actorId < first->actorId))
            {
                first = member;
            }
        }
        return first;
    }

    bool TrySacredPrism()
    {
        const ActionInfo* prism = Find(kAbSacredPrism);
        if (prism == nullptr || (prism->statusId != 0U && self_.HasStatus(prism->statusId)))
        {
            return false;
        }
        return UseOnSelf(*prism);
    }

    // Regen on the stack before the hit: members in reach without it, the tank first, then the lowest HP.
    bool TryGatherRegen()
    {
        const ActionInfo* regen = Find(kSpellRegen);
        if (regen == nullptr || !HasMpAfter(*regen, CureReserve()))
        {
            return false;
        }
        std::vector<const MemberView*> patients;
        for (const MemberView* member : HealableMembers())
        {
            if (!member->HasStatus(kStatusRegen) && GapTo(*member) <= regen->range)
            {
                patients.push_back(member);
            }
        }
        if (patients.empty())
        {
            return false;
        }
        std::stable_sort(patients.begin(), patients.end(), [](const MemberView* a, const MemberView* b)
                         {
                             const int tankA = a->role == Role::Tank ? 0 : 1;
                             const int tankB = b->role == Role::Tank ? 0 : 1;
                             return tankA != tankB ? tankA < tankB : a->HpPercent() < b->HpPercent();
                         });
        return Use(*regen, patients.front()->actorId);
    }

    // Recovery: Benediction as soon as enough members in its reach are below the heal threshold.
    bool TryRecoveryBenediction()
    {
        const ActionInfo* benediction = Find(kAbBenediction);
        if (benediction == nullptr)
        {
            return false;
        }
        std::size_t patients = 0U;
        for (const MemberView* member : HealableMembers())
        {
            if (member->HpPercent() < kHealThresholdCombat && HorizontalDistance(self_.position, member->position) <= benediction->aoeRadius)
            {
                ++patients;
            }
        }
        return patients >= kBenedictionPatients && UseOnSelf(*benediction);
    }

    // A gather: the healer holds still and shields the stack with Sacred Prism and Stoneskin, then Regens
    // it; everyone else runs to it. A recovery gather keeps the stack after the hit: Benediction from the
    // other healer, Sacred Prism and Curaga from the stack's healer. Nullopt without a healer trust.
    [[nodiscard]] bool GatherNearlyOver() const
    {
        const std::uint64_t ends = v_.encounter.gatherEndsAtMillis;
        if (ends != 0U)
        {
            return v_.nowMillis + kGatherLastMillis >= ends;
        }
        return v_.nowMillis >= m_.gatherSinceMillis + kGatherWaitMillis;
    }

    // Shield the stack: wait until every member is within reach (or the window is nearly over), then
    // Sacred Prism and Stoneskin on whoever lacks it. True while the shield is still pending.
    bool GatherShieldTick()
    {
        std::vector<const MemberView*> lacking;
        bool                           stacked = true;
        for (const MemberView* member : HealableMembers())
        {
            if (member->actorId != self_.actorId && HorizontalDistance(self_.position, member->position) > kGatherReach)
            {
                stacked = false;
            }
            if (!member->HasStatus(kStatusStoneskin))
            {
                lacking.push_back(member);
            }
        }
        if (lacking.empty())
        {
            return false;
        }
        if (!stacked && !GatherNearlyOver())
        {
            return true;
        }
        if (TrySacredPrism())
        {
            return true;
        }
        const ActionInfo* stoneskin = Find(kSpellStoneskin);
        if (stoneskin == nullptr || !HasMpAfter(*stoneskin, 0))
        {
            return false;
        }
        // Itself when it lacks the status (the circle forms around the target), else the nearest member without.
        const MemberView* target = nullptr;
        for (const MemberView* member : lacking)
        {
            if (member->actorId == self_.actorId)
            {
                target = member;
                break;
            }
            if (GapTo(*member) <= stoneskin->range && (target == nullptr || GapTo(*member) < GapTo(*target)))
            {
                target = member;
            }
        }
        if (target != nullptr)
        {
            Use(*stoneskin, target->actorId);
        }
        return true;
    }

    [[nodiscard]] std::optional<Intent> ThinkGather()
    {
        if (m_.gatherSinceMillis == 0U)
        {
            m_.gatherSinceMillis = v_.nowMillis;
        }
        const MemberView* healer = GatherHealer();
        if (healer == nullptr)
        {
            return std::nullopt;
        }
        if (self_.engaged)
        {
            m_.engagedTargetId = 0U;
            m_.goal            = StandGoal(0U);
            return Intent{ IntentKind::Disengage, 0U, 0U };
        }
        if (v_.casting)
        {
            return Intent{};
        }
        const bool recovering = v_.encounter.gatherRecovery;

        if (healer->actorId == self_.actorId)
        {
            SetGoal(StandGoal(0U));
            if (v_.busy)
            {
                return Intent{};
            }
            if (recovering)
            {
                if (!(PartyNeedsHealing(kHealThresholdCombat) && TrySacredPrism()))
                {
                    TryHeal(true);
                }
            }
            else if (!GatherShieldTick())
            {
                TryGatherRegen();
            }
            return FinishThink();
        }

        const Vec3 spot = GatherSpot(healer->position, v_.summonRank, self_.position.y);
        if (HorizontalDistance(self_.position, spot) > kGatherArrive)
        {
            SetGoal(MoveGoal{ spot, kEncounterArrive, kMoveRun, 0U });
            return Intent{};
        }
        SetGoal(StandGoal(0U));
        if (self_.role == Role::Healer && !v_.busy)
        {
            if (recovering)
            {
                if (!TryRecoveryBenediction())
                {
                    TryHeal(true);
                }
            }
            else
            {
                TryGatherRegen();
            }
        }
        return FinishThink();
    }

    // ---- Healer ----

    [[nodiscard]] bool CanHeal() const
    {
        return Find(kSpellCure) != nullptr || Find(kSpellCura) != nullptr || Find(kSpellCuraga) != nullptr;
    }

    [[nodiscard]] bool PartyNeedsHealing(double threshold) const
    {
        if (!CanHeal())
        {
            return false;
        }
        const auto healable = HealableMembers();
        return std::any_of(healable.begin(), healable.end(), [threshold](const MemberView* member)
                           {
                               return member->HpPercent() < threshold;
                           });
    }

    [[nodiscard]] int CureReserve() const
    {
        const ActionInfo* cure = Find(kSpellCure);
        return cure != nullptr ? kCureMpReserveCasts * static_cast<int>(cure->mpCost) : 0;
    }

    [[nodiscard]] std::vector<std::uint32_t> MobVictims() const
    {
        std::vector<std::uint32_t> victims;
        for (const MobView& mob : v_.mobs)
        {
            if (NearLeader(mob) && FindMember(mob.targetActorId) != nullptr)
            {
                victims.push_back(mob.targetActorId);
            }
        }
        return victims;
    }

    bool TryHeal(bool inCombat)
    {
        if (self_.role != Role::Healer || v_.casting || v_.busy)
        {
            return false;
        }
        const ActionInfo* cure   = Find(kSpellCure);
        const ActionInfo* cura   = Find(kSpellCura);
        const ActionInfo* curaga = Find(kSpellCuraga);
        if (cure == nullptr && cura == nullptr && curaga == nullptr)
        {
            return false;
        }

        const double                     threshold = inCombat ? kHealThresholdCombat : kHealThresholdIdle;
        const auto                       members   = HealableMembers();
        const std::vector<std::uint32_t> victims   = inCombat ? MobVictims() : std::vector<std::uint32_t>{};

        const auto urgency = [&](const MemberView* member)
        {
            return member->HpPercent() - (Contains(victims, member->actorId) ? 10.0 : 0.0) -
                   (member->actorId == leader_.actorId ? 5.0 : 0.0);
        };
        std::vector<const MemberView*> patients;
        for (const MemberView* member : members)
        {
            if (member->HpPercent() < threshold)
            {
                patients.push_back(member);
            }
        }
        if (patients.empty())
        {
            return false;
        }
        std::stable_sort(patients.begin(), patients.end(), [&](const MemberView* a, const MemberView* b)
                         {
                             return urgency(a) < urgency(b);
                         });

        if (curaga != nullptr && patients.size() >= kCuragaMinPatients && canUse_(curaga->id, self_.actorId))
        {
            if (TryCuraga(*curaga, members, patients))
            {
                return true;
            }
        }

        for (const MemberView* patient : patients)
        {
            std::vector<const ActionInfo*> heals;
            if (patient->HpPercent() < kHealBigPercent)
            {
                heals = { cura, cure };
            }
            else
            {
                heals = { cure, cura };
            }
            heals.erase(std::remove(heals.begin(), heals.end(), nullptr), heals.end());
            if (heals.empty())
            {
                continue;
            }

            double range = heals.front()->range;
            for (const ActionInfo* heal : heals)
            {
                range = std::min(range, static_cast<double>(heal->range));
            }
            if (!AnyAffordable(heals))
            {
                continue;
            }
            if (GapTo(*patient) > range)
            {
                ApproachMember(*patient, range);
                return true;
            }
            for (const ActionInfo* heal : heals)
            {
                if (Use(*heal, patient->actorId))
                {
                    return true;
                }
            }
            if (HoldToCast(heals, patient->actorId))
            {
                return true;
            }
        }
        return false;
    }

    // An approach only helps when the trust could pay for the cast once in range.
    [[nodiscard]] bool AnyAffordable(const std::vector<const ActionInfo*>& actions) const
    {
        return std::any_of(actions.begin(), actions.end(), [this](const ActionInfo* action)
                           {
                               return HasMpAfter(*action, 0);
                           });
    }

    // Admission refuses a cast while the trust walks: stop now so the next think can start it.
    bool HoldToCast(const std::vector<const ActionInfo*>& actions, std::uint32_t targetActorId)
    {
        const bool timed = std::any_of(actions.begin(), actions.end(), [this](const ActionInfo* action)
                                       {
                                           return action->castMillis > 0U && HasMpAfter(*action, 0);
                                       });
        if (!v_.moving || !timed)
        {
            return false;
        }
        SetGoal(StandGoal(targetActorId));
        return true;
    }

    bool TryCuraga(const ActionInfo& curaga, const std::vector<const MemberView*>& members, const std::vector<const MemberView*>& patients)
    {
        const double      radius  = std::max(0.5, static_cast<double>(curaga.aoeRadius) - kAoeMargin);
        const MemberView* centre  = nullptr;
        std::size_t       covered = 0U;
        for (const MemberView* candidate : members)
        {
            const std::size_t count = static_cast<std::size_t>(std::count_if(
                patients.begin(), patients.end(), [&](const MemberView* patient)
                {
                    return HorizontalDistance(candidate->position, patient->position) <= radius;
                }));
            if (count > covered)
            {
                centre  = candidate;
                covered = count;
            }
        }
        if (centre == nullptr || covered < kCuragaMinPatients)
        {
            return false;
        }
        if (!HasMpAfter(curaga, 0))
        {
            return false;
        }
        if (GapTo(*centre) > curaga.range)
        {
            ApproachMember(*centre, curaga.range);
            return true;
        }
        return Use(curaga, centre->actorId) || HoldToCast({ &curaga }, centre->actorId);
    }

    // Raise a KO member (the leader first) while the leader is out of combat.
    bool TryRaise()
    {
        const ActionInfo* raise = Find(kSpellRaise);
        if (self_.role != Role::Healer || raise == nullptr || LeaderInCombat())
        {
            return false;
        }
        std::vector<const MemberView*> ordered = members_;
        std::stable_sort(ordered.begin(), ordered.end(), [this](const MemberView* a, const MemberView* b)
                         {
                             return (a->actorId == leader_.actorId ? 0 : 1) < (b->actorId == leader_.actorId ? 0 : 1);
                         });
        for (const MemberView* member : ordered)
        {
            if (!member->ko || !member->available)
            {
                continue;
            }
            if (!HasMpAfter(*raise, 0))
            {
                return false;
            }
            if (GapTo(*member) > raise->range)
            {
                ApproachMember(*member, raise->range);
                return true;
            }
            if (Use(*raise, member->actorId) || HoldToCast({ raise }, member->actorId))
            {
                return true;
            }
        }
        return false;
    }

    // Protect (a circle around its target) once every alive member without it fits in one circle; after
    // a wait, wherever one cast reaches the most.
    bool TryBuff(int reserveMp)
    {
        const ActionInfo* protect = Find(kSpellProtect);
        if (self_.role != Role::Healer || protect == nullptr || !HasMpAfter(*protect, reserveMp))
        {
            return false;
        }

        const auto                     members = HealableMembers();
        std::vector<const MemberView*> unprotected;
        for (const MemberView* member : members)
        {
            if (!member->HasStatus(kStatusProtect) && !member->HasStatus(kStatusProtect2))
            {
                unprotected.push_back(member);
            }
        }
        if (unprotected.empty())
        {
            m_.protectWaitSince = 0U;
            return false;
        }

        const double radius = std::max(0.5, static_cast<double>(protect->aoeRadius) - kAoeMargin);

        std::vector<const MemberView*> centres = members;
        std::stable_sort(centres.begin(), centres.end(), [this](const MemberView* a, const MemberView* b)
                         {
                             return (a->actorId == leader_.actorId ? 0 : 1) < (b->actorId == leader_.actorId ? 0 : 1);
                         });
        const MemberView* centre  = nullptr;
        std::size_t       covered = 0U;
        for (const MemberView* candidate : centres)
        {
            const std::size_t count = static_cast<std::size_t>(std::count_if(
                unprotected.begin(), unprotected.end(), [&](const MemberView* other)
                {
                    return HorizontalDistance(candidate->position, other->position) <= radius;
                }));
            if (count > covered)
            {
                centre  = candidate;
                covered = count;
            }
        }
        if (centre == nullptr)
        {
            return false;
        }

        if (covered < unprotected.size())
        {
            if (m_.protectWaitSince == 0U)
            {
                m_.protectWaitSince = v_.nowMillis;
            }
            if (v_.nowMillis - m_.protectWaitSince < kProtectGatherMillis)
            {
                return false;
            }
        }

        if (GapTo(*centre) > protect->range)
        {
            ApproachMember(*centre, protect->range);
            return true;
        }
        if (!Use(*protect, centre->actorId))
        {
            return false;
        }
        m_.protectWaitSince = 0U;
        return true;
    }

    // Stoneskin / Regen on the member the target is hitting, when it lacks the status.
    bool TryVictimBuff(const MobView& mob, std::uint32_t actionId, std::uint32_t statusId, int reserveMp)
    {
        const ActionInfo* action = Find(actionId);
        if (action == nullptr)
        {
            return false;
        }
        const MemberView* victim = FindMember(mob.targetActorId);
        if (victim == nullptr || !IsHealable(*victim) || victim->HasStatus(statusId) || !HasMpAfter(*action, reserveMp) ||
            GapTo(*victim) > action->range)
        {
            return false;
        }
        return Use(*action, victim->actorId);
    }

    bool TryStoneskin(const MobView& mob, int reserveMp)
    {
        return TryVictimBuff(mob, kSpellStoneskin, kStatusStoneskin, reserveMp);
    }

    bool TryRegen(const MobView& mob, int reserveMp)
    {
        return TryVictimBuff(mob, kSpellRegen, kStatusRegen, reserveMp);
    }

    bool TryBenediction()
    {
        const ActionInfo* benediction = Find(kAbBenediction);
        if (benediction == nullptr)
        {
            return false;
        }
        std::size_t patients = 0U;
        for (const MemberView* member : HealableMembers())
        {
            if (member->HpPercent() <= kBenedictionHpPercent &&
                HorizontalDistance(self_.position, member->position) <= benediction->aoeRadius)
            {
                ++patients;
            }
        }
        return patients >= kBenedictionPatients && UseOnSelf(*benediction);
    }

    bool TryHolySuccor(const MobView& mob)
    {
        const ActionInfo* succor = Find(kSpellHolySuccor);
        if (succor == nullptr || mob.targetActorId != self_.actorId)
        {
            return false;
        }
        const MemberView* patient = nullptr;
        for (const MemberView* member : HealableMembers())
        {
            if (member->HpPercent() < kHolySuccorCritical && (patient == nullptr || member->HpPercent() < patient->HpPercent()))
            {
                patient = member;
            }
        }
        return patient != nullptr && GapTo(*patient) <= succor->range && Use(*succor, patient->actorId);
    }

    [[nodiscard]] static bool IsDamageSpell(const ActionInfo& action) noexcept
    {
        return action.kind == ActionKind::Spell && action.target == ActionTarget::Hostile && action.statusId != kStatusSleep;
    }

    [[nodiscard]] std::vector<const ActionInfo*> DamageSpells() const
    {
        std::vector<const ActionInfo*> spells;
        for (const ActionInfo& action : v_.actions)
        {
            if (IsDamageSpell(action))
            {
                spells.push_back(&action);
            }
        }
        return spells;
    }

    // An area action would also hit an enemy nobody in the party is fighting.
    [[nodiscard]] bool HitsBystander(const ActionInfo& action, const MobView& target) const
    {
        if (action.aoeRadius <= 0.0F || action.aoeFriendly)
        {
            return false;
        }
        const Vec3&  origin = action.aoeOnCaster || action.target == ActionTarget::Self ? self_.position : target.position;
        const double reach  = static_cast<double>(action.aoeRadius) + kBystanderMargin;
        return std::any_of(v_.mobs.begin(), v_.mobs.end(), [&](const MobView& mob)
                           {
                               return mob.actorId != target.actorId && !mob.hatesParty &&
                                      HorizontalDistance(origin, mob.position) <= reach;
                           });
    }

    // Admission passes a self-aimed area at any distance, and a cone at a foe in command range that its
    // sector may not cover, so reach is checked here.
    [[nodiscard]] bool Reaches(const ActionInfo& action, const MobView& mob) const
    {
        const bool self = action.target == ActionTarget::Self;
        if (action.aoeRadius <= 0.0F)
        {
            return true;
        }
        if (action.cone.angle > 0.0)
        {
            const double dx = mob.position.x - self_.position.x;
            const double dz = mob.position.z - self_.position.z;
            // A targeted cone points from the trust to its foe.
            const double facing = self ? self_.rotation : std::atan2(dx, dz);
            return ConeAreaGap(action.cone, facing, dx, dz) <= mob.bodyRadius;
        }
        return !self || HorizontalDistance(self_.position, mob.position) - mob.bodyRadius <= action.aoeRadius;
    }

    // Live combo follow-up first; else an opener: one the target does not carry yet, then one that starts a
    // combo on the bar, then the highest level. A caster low on MP picks the cheapest opener.
    bool TrySpellOffense(const MobView& mob, int reserveMp)
    {
        const auto spells = DamageSpells();
        if (spells.empty())
        {
            return false;
        }
        const auto castable = [&](const ActionInfo& spell)
        {
            return canUse_(spell.id, mob.actorId) && HasMpAfter(spell, reserveMp) && !HitsBystander(spell, mob);
        };

        const auto combo = LiveCombo();
        for (const ActionInfo* spell : spells)
        {
            if (Contains(combo, spell->id) && castable(*spell))
            {
                return Use(*spell, mob.actorId);
            }
        }

        std::vector<const ActionInfo*> openers;
        for (const ActionInfo* spell : spells)
        {
            if (spell->comboStep <= 1U && castable(*spell))
            {
                openers.push_back(spell);
            }
        }
        if (openers.empty())
        {
            return false;
        }

        const auto onBar = [&](std::uint32_t id)
        {
            return id != 0U && std::any_of(spells.begin(), spells.end(), [id](const ActionInfo* spell)
                                           {
                                               return spell->id == id;
                                           });
        };
        const auto alreadyOnTarget = [&](const ActionInfo* spell)
        {
            return spell->statusId != 0U && mob.HasStatus(spell->statusId);
        };
        const auto startsCombo = [&](const ActionInfo* spell)
        {
            return onBar(spell->comboNext1) || onBar(spell->comboNext2);
        };

        if (self_.role == Role::Caster && self_.MpPercent() < kCasterLowMpPercent)
        {
            std::stable_sort(openers.begin(), openers.end(), [](const ActionInfo* a, const ActionInfo* b)
                             {
                                 return a->mpCost < b->mpCost;
                             });
        }
        else
        {
            std::stable_sort(openers.begin(), openers.end(), [&](const ActionInfo* a, const ActionInfo* b)
                             {
                                 const int stale = (alreadyOnTarget(a) ? 1 : 0) - (alreadyOnTarget(b) ? 1 : 0);
                                 if (stale != 0)
                                 {
                                     return stale < 0;
                                 }
                                 const int combos = (startsCombo(a) ? 0 : 1) - (startsCombo(b) ? 0 : 1);
                                 if (combos != 0)
                                 {
                                     return combos < 0;
                                 }
                                 return a->level > b->level;
                             });
        }
        return Use(*openers.front(), mob.actorId);
    }

    // With a tank in the party: once the mob targets this trust, or its enmity reaches the hold percentage of
    // the top entry, offense stops until the tank is ahead again.
    [[nodiscard]] bool NearTopOfHate(const MobView& mob, double holdPercent) const
    {
        if (!TankInParty())
        {
            return false;
        }
        if (mob.targetActorId == self_.actorId)
        {
            return true;
        }
        if (mob.trustEnmity == 0U)
        {
            return false;
        }
        return mob.topEnmity > 0U &&
               static_cast<double>(mob.trustEnmity) * 100.0 >= static_cast<double>(mob.topEnmity) * holdPercent;
    }

    bool TryFreeze(const MobView& mob)
    {
        const ActionInfo* freeze = Find(kSpellFreeze);
        return freeze != nullptr && HasMpAfter(*freeze, 0) && Use(*freeze, mob.actorId);
    }

    // ---- Abilities ----

    [[nodiscard]] std::uint32_t PreferredFists() const
    {
        for (const std::uint32_t id : { kAbFistsOfFire, kAbFistsOfWind, kAbFistsOfEarth })
        {
            if (Find(id) != nullptr)
            {
                return id;
            }
        }
        return 0U;
    }

    [[nodiscard]] bool CommandReady(std::uint32_t id) const
    {
        return Find(id) != nullptr && canUse_(id, self_.actorId);
    }

    [[nodiscard]] std::uint32_t StatusOf(std::uint32_t id) const
    {
        const ActionInfo* action = Find(id);
        return action != nullptr ? action->statusId : 0U;
    }

    [[nodiscard]] std::size_t CountHealableBelow(double threshold) const
    {
        std::size_t count = 0U;
        for (const MemberView* member : HealableMembers())
        {
            if (member->HpPercent() < threshold)
            {
                ++count;
            }
        }
        return count;
    }

    [[nodiscard]] bool AbilityWanted(const ActionInfo& ability, const MobView& mob) const
    {
        const bool   attacked = mob.targetActorId == self_.actorId;
        const double hpp      = self_.HpPercent();
        const double mpp      = self_.MpPercent();
        const bool   wsReady  = self_.tp >= kWeaponSkillTp;

        switch (ability.id)
        {
            case kAbRampart:
                return self_.role == Role::Tank && mob.trustEnmity > 0U; // its enmity goes to mobs that hate the trust
            case kAbSentinel:
                return self_.role == Role::Tank || hpp < 50.0;
            case kAbAegisBoon:
            case kAbOutmaneuver:
            case kAbForesight:
            case kAbVengeance:
            case kAbAntagonize:
            case kAbRampage:
            case kAbFeatherfoot:
            case kAbDreadSpike:
                return attacked;
            case kAbDivineVeil:
                return attacked && hpp < 70.0;
            case kAbHallowedGround:
                return attacked && hpp <= 20.0;
            case kAbBloodbath:
                return hpp < 70.0 && wsReady;
            case kAbBerserk:
                return !attacked && !self_.HasStatus(StatusOf(kAbRampage));
            case kAbMightyStrikes:
            case kAbHundredFists:
            case kAbKeenFlurry:
            case kAbHawksEye:
            case kAbDragonfireDive:
                return wsReady;
            case kAbSecondWind:
                return hpp < 50.0;
            case kAbBlindside:
                return wsReady && SideOf(self_.position, mob.position, mob.rotation) == Side::Rear;
            case kAbFistsOfFire:
            case kAbFistsOfWind:
            case kAbFistsOfEarth:
                return ability.id == PreferredFists() && mpp > 20.0;
            case kAbShoulderTackle:
                return true;
            case kAbSpinningHeel:
                return !self_.HasStatus(kStatusHundredFists) && !CommandReady(kAbHundredFists);
            case kAbInvigorate:
                return self_.tp < kWeaponSkillTp;
            case kAbBloodForBlood:
                return hpp > 60.0 && wsReady;
            case kAbLifeSurge:
                return hpp < 40.0 && !self_.HasStatus(kStatusPowerSurge);
            case kAbElusiveJump:
            case kAbQuellingStrike:
            case kAbChameleon:
                return attacked && TankInParty();
            // always wanted: the status check keeps them from toggling off
            case kAbPowerSurge:
            case kAbJump:
            case kAbRagingStrike:
            case kAbBarrage:
            case kAbBattleVoice:
            case kAbDarkSeal:
            case kAbExcruciate:
                return true;
            case kAbShroudOfSaints:
                return (attacked && TankInParty()) || mpp < 50.0;
            case kAbBlissfulMind:
                return self_.HasStatus(kStatusFullyBlissful) || (mpp < 60.0 && hpp > 80.0 && !attacked);
            case kAbSacredPrism:
                return PartyNeedsHealing(kHealThresholdCombat) && CountHealableBelow(kHealThresholdCombat) >= 2U;
            case kAbParsimony:
                return mpp < 70.0;
            case kAbNecrogenesis:
                return hpp < 70.0;
            case kAbConvert:
                return mpp < 20.0 && hpp > 80.0 && !attacked;
            default:
                return false; // Taunt, Cover, Collusion, Cleric Stance, Resonance, Decoy, Refill, ...
        }
    }

    bool TryAbilities(const MobView& mob)
    {
        for (const ActionInfo* ability : ActionsOfKind(ActionKind::Ability))
        {
            if (ability->statusId != 0U && self_.HasStatus(ability->statusId))
            {
                continue;
            }
            if (AbilityWanted(*ability, mob) && UseAbility(*ability, mob))
            {
                return true;
            }
        }
        return false;
    }

    // Flash / Provoke on recast; the bigger enmity tool first when the mob is not on the trust yet.
    bool TryTankEnmity(const MobView& mob)
    {
        const bool                         attacked = mob.targetActorId == self_.actorId;
        const std::array<std::uint32_t, 2> order    = attacked ? std::array<std::uint32_t, 2>{ kAbFlash, kAbProvoke }
                                                               : std::array<std::uint32_t, 2>{ kAbProvoke, kAbFlash };
        for (const std::uint32_t id : order)
        {
            const ActionInfo* action = Find(id);
            if (action != nullptr && !HitsBystander(*action, mob) && UseAbility(*action, mob))
            {
                return true;
            }
        }
        return false;
    }

    bool TryLightShot(const MobView& mob)
    {
        const ActionInfo* shot = Find(kAbLightShot);
        return shot != nullptr && UseAbility(*shot, mob);
    }

    bool TryWeaponSkill(const MobView& mob)
    {
        const auto skills = ActionsOfKind(ActionKind::WeaponSkill);
        if (skills.empty())
        {
            return false;
        }
        const auto combo   = LiveCombo();
        const bool tank    = self_.role == Role::Tank;
        const auto mySide  = static_cast<std::uint8_t>(SideOf(self_.position, mob.position, mob.rotation));
        const auto isOnBar = [&](std::uint32_t id)
        {
            return id != 0U && std::any_of(skills.begin(), skills.end(), [id](const ActionInfo* skill)
                                           {
                                               return skill->id == id;
                                           });
        };
        // A combo follow-up costs no TP; anything else needs its cost.
        const auto affordable = [&](const ActionInfo& skill)
        {
            return Contains(combo, skill.id) || self_.tp >= skill.tpCost;
        };

        // A tank's combo of choice is its enmity combo: it takes that follow-up over any other.
        if (tank)
        {
            for (const EnmityCombo& enmity : kTankEnmityCombos)
            {
                if (!Contains(combo, enmity.followUp))
                {
                    continue;
                }
                const ActionInfo* follow = Find(enmity.followUp);
                if (follow != nullptr && follow->kind == ActionKind::WeaponSkill && canUse_(follow->id, mob.actorId) &&
                    Reaches(*follow, mob) && !HitsBystander(*follow, mob))
                {
                    return Use(*follow, mob.actorId);
                }
            }
        }

        const ActionInfo* pick      = nullptr;
        int               pickScore = 0;
        for (const ActionInfo* skill : skills)
        {
            if (!affordable(*skill) || !canUse_(skill->id, mob.actorId) || !Reaches(*skill, mob) || HitsBystander(*skill, mob))
            {
                continue;
            }
            if (Contains(combo, skill->id))
            {
                pick = skill;
                break;
            }
            int score = 0;
            if (skill->procOnly)
            {
                score = kScoreProc;
            }
            else if (skill->comboStep <= 1U)
            {
                score = static_cast<int>(skill->level);
                if ((skill->sideMask & mySide) != 0U)
                {
                    score += kScorePositional;
                }
                if (isOnBar(skill->comboNext1) || isOnBar(skill->comboNext2))
                {
                    score += kScoreOpensCombo;
                }
                if (tank && StartsEnmityCombo(skill->id, isOnBar))
                {
                    score += kScoreTankEnmityStart;
                }
            }
            else
            {
                continue;
            }
            if (pick == nullptr || score > pickScore)
            {
                pick      = skill;
                pickScore = score;
            }
        }
        return pick != nullptr && Use(*pick, mob.actorId);
    }

    template <typename OnBar>
    [[nodiscard]] static bool StartsEnmityCombo(std::uint32_t openerId, const OnBar& isOnBar)
    {
        return std::any_of(kTankEnmityCombos.begin(), kTankEnmityCombos.end(), [&](const EnmityCombo& enmity)
                           {
                               return enmity.opener == openerId && isOnBar(enmity.followUp);
                           });
    }

    // ---- Songs ----

    // Ballad on casters and healer, Paeon on melee, Minuet (else Paeon) on the bard alone. The view has no
    // song source, so any bard's song counts as sung.
    bool TrySong()
    {
        std::vector<const MemberView*> casters;
        std::vector<const MemberView*> melee;
        for (const MemberView* member : members_)
        {
            if (member->ko || !member->available)
            {
                continue;
            }
            if (member->role == Role::Caster || member->role == Role::Healer)
            {
                casters.push_back(member);
            }
            else if (member->role == Role::Melee && member->actorId != self_.actorId)
            {
                melee.push_back(member);
            }
        }
        const auto distance = [this](const MemberView* member)
        {
            return HorizontalDistance(self_.position, member->position);
        };

        std::vector<const MemberView*> needBallad;
        for (const MemberView* member : casters)
        {
            if (!member->HasStatus(kStatusBallad))
            {
                needBallad.push_back(member);
            }
        }
        if (!needBallad.empty())
        {
            const ActionInfo* ballad = Find(kSpellBallad);
            if (ballad != nullptr && std::any_of(needBallad.begin(), needBallad.end(), [&](const MemberView* member)
                                                 {
                                                     return distance(member) <= kSongReach;
                                                 }))
            {
                return HasMpAfter(*ballad, 0) && UseOnSelf(*ballad);
            }
        }

        std::vector<const MemberView*> needPaeon;
        for (const MemberView* member : melee)
        {
            if (!member->HasStatus(kStatusPaeon))
            {
                needPaeon.push_back(member);
            }
        }
        const ActionInfo* paeon = Find(kSpellPaeon);
        if (!needPaeon.empty() && paeon != nullptr)
        {
            const bool reachAll = std::all_of(needPaeon.begin(), needPaeon.end(), [&](const MemberView* member)
                                              {
                                                  return distance(member) <= kSongReach;
                                              });
            // A new song replaces the bard's previous one: do not overwrite a Ballad that is reaching a caster.
            const bool spareBallad = std::none_of(casters.begin(), casters.end(), [&](const MemberView* member)
                                                  {
                                                      return member->HasStatus(kStatusBallad) &&
                                                             distance(member) <= kSongCircle + 0.5;
                                                  });
            return reachAll && spareBallad && HasMpAfter(*paeon, 0) && UseOnSelf(*paeon);
        }

        if (casters.empty() && melee.empty())
        {
            for (const std::uint32_t id : { kSpellMinuet, kSpellPaeon })
            {
                const ActionInfo* song = Find(id);
                if (song == nullptr)
                {
                    continue;
                }
                const std::uint32_t status = id == kSpellMinuet ? kStatusMinuet : kStatusPaeon;
                if (self_.HasStatus(status))
                {
                    return false;
                }
                return HasMpAfter(*song, 0) && UseOnSelf(*song);
            }
        }
        return false;
    }

    [[nodiscard]] double OffensiveSpellRange() const
    {
        double best = 0.0;
        for (const ActionInfo* spell : DamageSpells())
        {
            best = std::max(best, static_cast<double>(spell->range));
        }
        return best > 0.0 ? best : kDefaultSpellRange;
    }

    [[nodiscard]] MoveGoal CombatGoal(const MobView& mob)
    {
        if (v_.encounter.active)
        {
            if (const std::optional<MoveGoal> spot = EncounterCombatGoal(mob))
            {
                return *spot;
            }
        }
        switch (self_.role)
        {
            case Role::Healer:
            case Role::Caster:
                return CasterGoal(mob);
            case Role::Ranged:
                return ArcherGoal(mob);
            case Role::Tank:
            case Role::Melee:
            default:
                return MeleeGoal(mob);
        }
    }

    // Casters and the healer stand inside their spell range, capped; closer is fine.
    [[nodiscard]] MoveGoal CasterGoal(const MobView& mob) const
    {
        const double want     = std::min(kCasterMaxStandRange, OffensiveSpellRange() - 2.0);
        const double distance = HorizontalDistance(self_.position, mob.position);
        if (distance <= want)
        {
            return StandGoal(mob.actorId);
        }
        return MoveGoal{ mob.position, want, kMoveActive, mob.actorId };
    }

    // Archer: between the minimum and maximum bow range. Too close: back off to min + extra, and with the mob
    // on the archer at most once per cooldown.
    [[nodiscard]] MoveGoal ArcherGoal(const MobView& mob)
    {
        const double distance = HorizontalDistance(self_.position, mob.position);
        if (distance > kArcMaxStandRange)
        {
            return MoveGoal{ mob.position, kArcMaxStandRange - 1.0, kMoveActive, mob.actorId };
        }
        if (distance < kArcMinStandRange)
        {
            const bool chased     = mob.targetActorId == self_.actorId;
            const bool cooledDown = v_.nowMillis >= m_.lastKiteMillis + kKiteCooldownMillis;
            const bool continuing = m_.lastKiteMillis != 0U && v_.nowMillis < m_.lastKiteMillis + kKiteContinueMillis;
            if (!chased || cooledDown || continuing)
            {
                if (chased && !continuing)
                {
                    m_.lastKiteMillis = v_.nowMillis;
                }
                const double away = distance < 0.05 ? self_.rotation + kPi : FacingTowards(mob.position, self_.position);
                return MoveGoal{ PointAt(mob.position, away, kArcMinStandRange + kRetreatExtra), 0.1, kMoveActive, mob.actorId };
            }
        }
        return StandGoal(mob.actorId);
    }

    // The side of its target a melee DPS trust wants: rear, or flank when its next positional skill needs it.
    // 0 for other roles and when the target is attacking this trust.
    [[nodiscard]] std::uint8_t WantedSides(const MobView& mob) const
    {
        if (self_.role != Role::Melee || mob.targetActorId == self_.actorId)
        {
            return 0U;
        }
        const std::uint8_t next  = NextPositional();
        const bool         flank = (next & kRearSide) == 0U && (next & kFlankSides) != 0U;
        return flank ? kFlankSides : kRearSide;
    }

    // Positional bits of the skill the trust would use next: the live combo's follow-up, else the first opener
    // with a rear or flank bonus. Recast state is not visible, so a skill on recast still counts.
    [[nodiscard]] std::uint8_t NextPositional() const
    {
        constexpr std::uint8_t sides  = kRearSide | kFlankSides;
        const auto             skills = ActionsOfKind(ActionKind::WeaponSkill);
        const auto             combo  = LiveCombo();
        for (const ActionInfo* skill : skills)
        {
            if (Contains(combo, skill->id))
            {
                return static_cast<std::uint8_t>(skill->sideMask & sides);
            }
        }
        for (const ActionInfo* skill : skills)
        {
            if (skill->comboStep <= 1U && !skill->procOnly && (skill->sideMask & sides) != 0U)
            {
                return static_cast<std::uint8_t>(skill->sideMask & sides);
            }
        }
        return 0U;
    }

    // Melee without a slot: close to stopping distance (surface gap kMeleeStopGap). Melee DPS trusts circle
    // to the rear or flank the target; tanks and trusts the target is attacking just close in.
    [[nodiscard]] MoveGoal PlainMeleeGoal(const MobView& mob) const
    {
        const double ring     = kPlayerBodyRadius + static_cast<double>(mob.bodyRadius) + kMeleeStopGap;
        const double distance = HorizontalDistance(self_.position, mob.position);
        const auto   wanted   = WantedSides(mob);
        const auto   mine     = static_cast<std::uint8_t>(SideOf(self_.position, mob.position, mob.rotation));
        const bool   onSide   = wanted == 0U || (wanted & mine) != 0U;

        if (distance <= ring + kMeleeSettleSlack && onSide)
        {
            return StandGoal(mob.actorId);
        }
        if (wanted == 0U)
        {
            return MoveGoal{ mob.position, ring, kMoveActive, mob.actorId };
        }

        const double bearing   = FacingTowards(mob.position, self_.position);
        double       slotAngle = mob.rotation + kPi;
        if ((wanted & kRearSide) == 0U)
        {
            const double right = mob.rotation + kPi / 2.0;
            const double left  = mob.rotation - kPi / 2.0;
            slotAngle          = std::abs(AngleDifference(right, bearing)) <= std::abs(AngleDifference(left, bearing)) ? right : left;
        }

        // Close to the target and on the wrong side: step around it instead of through it.
        double destAngle = slotAngle;
        double radius    = ring;
        if (distance <= ring + kMeleeBand)
        {
            const double diff = AngleDifference(slotAngle, bearing);
            if (std::abs(diff) > kPi / 2.0)
            {
                destAngle = bearing + (diff < 0.0 ? -kMeleeArcStep : kMeleeArcStep);
                radius    = std::max(ring, distance);
            }
        }
        return MoveGoal{ PointAt(mob.position, destAngle, radius), kMeleeSlotTolerance, kMoveActive, mob.actorId };
    }

    // ---- Melee slots ----

    // The slot point is on walkable ground (not off a ledge or inside a wall).
    [[nodiscard]] bool CanStandAt(const MobView& mob, double angle, double ring) const
    {
        if (!terrain_.standable)
        {
            return true;
        }
        Vec3 point = PointAt(mob.position, angle, ring);
        point.y    = mob.position.y;
        return terrain_.standable(point).has_value();
    }

    [[nodiscard]] static double MinGap(double angle, const std::vector<double>& taken) noexcept
    {
        double gap = 2.0 * kPi;
        for (const double other : taken)
        {
            gap = std::min(gap, std::abs(AngleDifference(angle, other)));
        }
        return gap;
    }

    [[nodiscard]] static bool InFront(const MobView& mob, double angle) noexcept
    {
        return std::abs(AngleDifference(angle, mob.rotation)) < kMeleeFrontHalfArc;
    }

    // No wanted side counts as a match.
    [[nodiscard]] static bool SideMatches(const MobView& mob, double angle, std::uint8_t wanted, double ring) noexcept
    {
        if (wanted == 0U)
        {
            return true;
        }
        const auto side = static_cast<std::uint8_t>(SideOf(PointAt(mob.position, angle, ring), mob.position, mob.rotation));
        return (side & wanted) != 0U;
    }

    // Angles around the mob an ally holds: a trust's reserved slot on this mob (even while it is still on
    // its way), else the angle of an ally standing in melee.
    [[nodiscard]] std::vector<double> MeleeAnglesTaken(const MobView& mob, double ring) const
    {
        std::vector<double> taken;
        const double        band = ring + kMeleeTakenReach + kMeleeBand;
        for (const MemberView* member : members_)
        {
            if (member->actorId == self_.actorId || member->ko || !member->available)
            {
                continue;
            }
            if (member->hasMeleeSlot && member->meleeTargetId == mob.actorId)
            {
                taken.push_back(member->meleeAngle);
            }
            else if (HorizontalDistance(member->position, mob.position) <= band)
            {
                taken.push_back(FacingTowards(mob.position, member->position));
            }
        }
        return taken;
    }

    // A party member standing closer than the separation minimum; a trust with a higher id makes room itself.
    [[nodiscard]] bool CrowdedByMember() const
    {
        for (const MemberView* member : members_)
        {
            if (member->actorId == self_.actorId || member->ko || !member->available || (member->isTrust && member->actorId > self_.actorId))
            {
                continue;
            }
            if (HorizontalDistance(self_.position, member->position) < kSeparationMin)
            {
                return true;
            }
        }
        return false;
    }

    // Reserves the angle around the mob this trust attacks from. Keeps the current one while it still has
    // room; otherwise scores the candidate angles by the gap to the nearest ally (capped at the even
    // spacing, so a fair share is enough), minus the walk around the mob and a penalty for the mob's front
    // when it is not attacking this trust. Candidates are tried best first, so the terrain is asked about
    // a few of them rather than all.
    void PickMeleeSlot(const MobView& mob, double ring)
    {
        const std::vector<double> taken   = MeleeAnglesTaken(mob, ring);
        const bool                hadSlot = m_.hasMeleeSlot && m_.meleeTargetId == mob.actorId;
        const double              current = hadSlot ? m_.meleeAngle : FacingTowards(mob.position, self_.position);
        const bool                tanking = mob.targetActorId == self_.actorId;
        const double              ideal   = 2.0 * kPi / static_cast<double>(taken.size() + 1U);
        const std::uint8_t        wanted  = WantedSides(mob);

        if (hadSlot && MinGap(current, taken) >= std::min(ideal * kMeleeKeepFraction, kMeleeKeepMax) &&
            (tanking || !InFront(mob, current)) && SideMatches(mob, current, wanted, ring) && CanStandAt(mob, current, ring))
        {
            return;
        }

        struct Candidate
        {
            double angle;
            double score;
        };

        std::array<Candidate, kMeleeCandidates + 1U> candidates{};
        for (std::size_t i = 0U; i < candidates.size(); ++i)
        {
            const double angle = i == 0U ? current : 2.0 * kPi * static_cast<double>(i - 1U) / static_cast<double>(kMeleeCandidates);
            double       score = std::min(MinGap(angle, taken), ideal) - kMeleeTravelWeight * std::abs(AngleDifference(angle, current));
            if (!tanking && InFront(mob, angle))
            {
                score -= kMeleeFrontPenalty;
            }
            if (wanted != 0U && SideMatches(mob, angle, wanted, ring))
            {
                score += kPositionalBonus;
            }
            candidates[i] = Candidate{ angle, score };
        }
        std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b)
                         {
                             return a.score > b.score;
                         });
        for (const Candidate& candidate : candidates)
        {
            // An angle another member already holds (within the slot tolerance) is not free.
            if (MinGap(candidate.angle, taken) * ring >= kMeleeSlotTolerance && CanStandAt(mob, candidate.angle, ring))
            {
                m_.hasMeleeSlot  = true;
                m_.meleeTargetId = mob.actorId;
                m_.meleeAngle    = candidate.angle;
                return;
            }
        }
        m_.hasMeleeSlot = false;
    }

    // Melee: go to this trust's reserved angle around the mob, straight from afar and round the mob rather
    // than through it once close, then hold. Without a standable slot the plain chase applies.
    [[nodiscard]] MoveGoal MeleeGoal(const MobView& mob)
    {
        const double ring     = kPlayerBodyRadius + static_cast<double>(mob.bodyRadius) + kMeleeStopGap;
        const double distance = HorizontalDistance(self_.position, mob.position);
        const auto   wanted   = WantedSides(mob);
        const auto   mine     = static_cast<std::uint8_t>(SideOf(self_.position, mob.position, mob.rotation));
        const bool   onSide   = wanted == 0U || (wanted & mine) != 0U;
        const double bearing  = FacingTowards(mob.position, self_.position);

        // Settled: hold wherever the trust stands while the mob stays in reach. A mob shuffles as it turns
        // and swings; chasing the exact slot after every shuffle would have the trusts scooting back and
        // forth. The reservation follows the trust's real angle so the others plan around where it stands.
        if (m_.meleeSettled && m_.hasMeleeSlot && m_.meleeTargetId == mob.actorId && distance <= ring + kMeleeSettleSlack && onSide &&
            !CrowdedByMember())
        {
            m_.meleeAngle = bearing;
            return StandGoal(mob.actorId);
        }
        m_.meleeSettled = false;

        PickMeleeSlot(mob, ring);
        if (!m_.hasMeleeSlot || m_.meleeTargetId != mob.actorId)
        {
            return PlainMeleeGoal(mob);
        }

        const Vec3 slot = PointAt(mob.position, m_.meleeAngle, ring);
        if (distance <= ring + 0.5 && HorizontalDistance(self_.position, slot) <= kMeleeSlotTolerance)
        {
            m_.meleeSettled = true;
            return StandGoal(mob.actorId);
        }

        Vec3 dest = slot;
        if (distance <= ring + kMeleeBand)
        {
            const double diff = AngleDifference(m_.meleeAngle, bearing);
            if (std::abs(diff) > kPi / 2.0)
            {
                dest = PointAt(mob.position, bearing + (diff < 0.0 ? -kMeleeArcStep : kMeleeArcStep), std::max(ring, distance));
            }
        }
        return MoveGoal{ dest, kMeleeSlotTolerance, kMoveActive, mob.actorId };
    }

    // ---- Follow ----

    [[nodiscard]] std::size_t Rank() const noexcept
    {
        return static_cast<std::size_t>(v_.summonRank);
    }

    // The formation's goal when the runtime fed one. Without it: single file behind a moving
    // leader along its facing, or the idle arc slot for the rank when it is still.
    [[nodiscard]] MoveGoal FollowGoal() const
    {
        if (v_.formationGoal.has_value())
        {
            return *v_.formationGoal;
        }
        if (v_.leaderMoving)
        {
            const double back  = kFollowBackBase + static_cast<double>(Rank()) * kFollowBackPerRank;
            const Vec3   point = PointAt(leader_.position, leader_.rotation + kPi, back);
            // A walking leader is matched at a walk unless the trust has fallen behind.
            const bool walk = leader_.moveState == kMoveWalk && HorizontalDistance(self_.position, point) <= kCatchUpDistance;
            return MoveGoal{ point, kFollowArrive, walk ? kMoveWalk : kMoveRun, 0U };
        }
        const std::size_t slot  = Rank() % kIdleAngles.size();
        const Vec3        point = PointAt(leader_.position, leader_.rotation + kIdleAngles[slot], kIdleRadii[slot]);
        const double      away  = HorizontalDistance(self_.position, point);
        return MoveGoal{ point, kFollowArrive, away > kIdleRunDistance ? kMoveRun : kMoveWalk, leader_.actorId };
    }
};

} // namespace

Role RoleOfClass(std::uint8_t classId) noexcept
{
    switch (classId)
    {
        case 3U: // GLA
        case 4U: // MRD
            return Role::Tank;
        case 7U: // ARC
            return Role::Ranged;
        case 22U: // THM
            return Role::Caster;
        case 23U: // CNJ
            return Role::Healer;
        default:
            return Role::Melee;
    }
}

Side SideOf(const Vec3& attacker, const Vec3& target, double targetRotation) noexcept
{
    constexpr double quarter = kPi / 2.0;
    double           angle   = std::atan2(attacker.x - target.x, attacker.z - target.z) - targetRotation + kPi / 4.0;
    angle                    = std::fmod(angle, 2.0 * kPi);
    if (angle < 0.0)
    {
        angle += 2.0 * kPi;
    }
    const auto quadrant = static_cast<int>(angle / quarter) % 4;
    return static_cast<Side>(1U << quadrant);
}

double FacingTowards(const Vec3& from, const Vec3& to) noexcept
{
    return std::atan2(to.x - from.x, to.z - from.z);
}

double HorizontalDistance(const Vec3& a, const Vec3& b) noexcept
{
    return std::hypot(b.x - a.x, b.z - a.z);
}

double MemberView::HpPercent() const noexcept
{
    return hpMax == 0U ? 0.0 : 100.0 * static_cast<double>(hp) / static_cast<double>(hpMax);
}

double MemberView::MpPercent() const noexcept
{
    return mpMax == 0U ? 0.0 : 100.0 * static_cast<double>(mp) / static_cast<double>(mpMax);
}

bool MemberView::HasStatus(std::uint32_t statusId) const noexcept
{
    return statusId != 0U && std::find(statuses.begin(), statuses.end(), statusId) != statuses.end();
}

bool MobView::HasStatus(std::uint32_t statusId) const noexcept
{
    return statusId != 0U && std::find(statuses.begin(), statuses.end(), statusId) != statuses.end();
}

Intent Think(const View& view, Memory& memory, const CanUse& canUse, const Terrain& terrain)
{
    const Intent intent = Brain(view, memory, canUse, terrain).Run();
    // Telegraphs resolve between thinks: with any in view the trust reconsiders every tick.
    if (!view.hazards.empty())
    {
        memory.nextThinkMillis = view.nowMillis;
    }
    return intent;
}

} // namespace bahamut::map::trust
