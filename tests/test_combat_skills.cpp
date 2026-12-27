#include "combat_skills.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <type_traits>

// Compile-time contract verification: SkillDefinition must stay trivially copyable.
static_assert(
    std::is_trivially_copyable_v<game_core::SkillDefinition>,
    "SkillDefinition must be trivially copyable");

namespace {

// 1.0e-5F tolerance accommodates single-precision float comparisons on starter definitions.
constexpr float kTolerance{1.0e-5F};

/**
 * @brief Checks whether two single-precision floats agree within an absolute tolerance.
 *
 * @param lhs First float value.
 * @param rhs Second float value.
 * @param tolerance Maximum allowed absolute difference.
 * @return true if |lhs - rhs| <= tolerance; false otherwise.
 */
[[nodiscard]] bool nearly_equal(const float lhs, const float rhs, const float tolerance) noexcept {
    return std::fabs(lhs - rhs) <= tolerance;
}

/**
 * @brief Evaluates a test assertion and prints a failure diagnostic to stderr when false.
 *
 * @param condition Assertion result to check.
 * @param message Human-readable label describing the check.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Emit failure lines immediately so CTest pinpoints the broken combat-skill invariant.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies all 4 starter SkillDefinitions, slot mappings, and invalid definition guards.
 *
 * @return true if all catalog and validation checks pass; false otherwise.
 */
[[nodiscard]] bool test_skill_catalog_and_validation() noexcept {
    bool ok{true};

    // Every starter skill slot [0, 3] maps to its expected SkillId; index 4 returns std::nullopt.
    ok = check(
             game_core::skill_id_from_slot(0U) == game_core::SkillId::QuickSlash &&
                 game_core::skill_id_from_slot(1U) == game_core::SkillId::ChargedThrust &&
                 game_core::skill_id_from_slot(2U) == game_core::SkillId::RangedBolt &&
                 game_core::skill_id_from_slot(3U) == game_core::SkillId::DodgeDash &&
                 (!game_core::skill_id_from_slot(4U).has_value()),
             "skill_id_from_slot maps slots 0..3 and rejects out-of-range slot 4") &&
         ok;

    // Validate all four starter skill descriptors and check signature cast move speed multipliers.
    const game_core::SkillDefinition& slash{
        game_core::get_skill_definition(game_core::SkillId::QuickSlash)};
    const game_core::SkillDefinition& thrust{
        game_core::get_skill_definition(game_core::SkillId::ChargedThrust)};
    const game_core::SkillDefinition& bolt{
        game_core::get_skill_definition(game_core::SkillId::RangedBolt)};
    const game_core::SkillDefinition& dodge{
        game_core::get_skill_definition(game_core::SkillId::DodgeDash)};

    ok = check(
             game_core::validate_skill_definition(slash) == game_core::ErrorCode::Ok &&
                 game_core::validate_skill_definition(thrust) == game_core::ErrorCode::Ok &&
                 game_core::validate_skill_definition(bolt) == game_core::ErrorCode::Ok &&
                 game_core::validate_skill_definition(dodge) == game_core::ErrorCode::Ok,
             "All four starter SkillDefinitions validate as ErrorCode::Ok") &&
         ok;

    ok = check(
             nearly_equal(slash.cast_move_speed_multiplier, 1.0F, kTolerance) &&
                 nearly_equal(thrust.cast_move_speed_multiplier, 0.45F, kTolerance) &&
                 thrust.hold_to_charge &&
                 nearly_equal(bolt.cast_move_speed_multiplier, 0.75F, kTolerance) &&
                 (!bolt.hold_to_charge) && nearly_equal(dodge.iframe_seconds, 0.22F, kTolerance),
             "Starter skills expose distinct cast speed multipliers and hold-to-charge flags") &&
         ok;

    // Reject invalid definitions (zero active time, speed > 2, NaN damage, missing shape params).
    game_core::SkillDefinition bad_active{slash};
    bad_active.active_seconds = 0.0F;
    game_core::SkillDefinition bad_speed{thrust};
    bad_speed.cast_move_speed_multiplier = 2.5F;
    game_core::SkillDefinition bad_proj{bolt};
    bad_proj.projectile_speed_mps = 0.0F;
    game_core::SkillDefinition bad_nan{slash};
    bad_nan.base_damage = std::numeric_limits<float>::quiet_NaN();
    ok = check(
             game_core::validate_skill_definition(bad_active) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::validate_skill_definition(bad_speed) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::validate_skill_definition(bad_proj) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::validate_skill_definition(bad_nan) ==
                     game_core::ErrorCode::InvalidArgument,
             "validate_skill_definition rejects zero active, invalid speed, bad shape, and NaN") &&
         ok;

    return ok;
}

/**
 * @brief Verifies sphere_intersects_aabb across interior, tangent, miss, and invalid inputs.
 *
 * @return true if all sphere-vs-AABB assertions pass; false otherwise.
 */
[[nodiscard]] bool test_sphere_intersects_aabb() noexcept {
    bool ok{true};
    const game_core::Aabb3D box{
        game_core::Vec3f{-1.0F, 0.0F, -1.0F},
        game_core::Vec3f{1.0F, 2.0F, 1.0F}};
    const game_core::Aabb3D invalid_box{
        game_core::Vec3f{2.0F, 0.0F, 0.0F},
        game_core::Vec3f{1.0F, 2.0F, 1.0F}};
    const float nan_val{std::numeric_limits<float>::quiet_NaN()};

    // Interior center, exact surface contact (distance == radius), and outside miss.
    ok = check(
             game_core::sphere_intersects_aabb(game_core::Vec3f{0.0F, 1.0F, 0.0F}, 0.3F, box) &&
                 game_core::sphere_intersects_aabb(game_core::Vec3f{1.5F, 1.0F, 0.0F}, 0.5F, box) &&
                 (!game_core::sphere_intersects_aabb(game_core::Vec3f{1.51F, 1.0F, 0.0F}, 0.5F, box)),
             "sphere_intersects_aabb detects interior, tangent contact, and outside miss") &&
         ok;

    // Invalid box, negative radius, and NaN center/radius must return false safely.
    ok = check(
             (!game_core::sphere_intersects_aabb(game_core::Vec3f{0.0F, 1.0F, 0.0F}, 0.5F, invalid_box)) &&
                 (!game_core::sphere_intersects_aabb(game_core::Vec3f{0.0F, 1.0F, 0.0F}, -0.1F, box)) &&
                 (!game_core::sphere_intersects_aabb(game_core::Vec3f{nan_val, 1.0F, 0.0F}, 0.5F, box)) &&
                 (!game_core::sphere_intersects_aabb(game_core::Vec3f{0.0F, 1.0F, 0.0F}, nan_val, box)),
             "sphere_intersects_aabb safely returns false on invalid box, negative radius, or NaN") &&
         ok;

    return ok;
}

/**
 * @brief Verifies melee_arc_hits_aabb across front hit, cone edge, behind, range, and height.
 *
 * @return true if all melee-arc assertions pass; false otherwise.
 */
[[nodiscard]] bool test_melee_arc_hits_aabb() noexcept {
    bool ok{true};
    const game_core::Vec3f origin{0.0F, 0.0F, 0.0F};
    // 0.96 rad (~55 deg half-angle) and 2.8 m range mirror starter QuickSlash geometry.
    constexpr float kRange{2.8F};
    constexpr float kHalfAngle{0.96F};
    constexpr float kMinY{-0.2F};
    constexpr float kMaxY{2.0F};

    // Straight ahead (-Z) target at z = -2.0 hits cleanly.
    const game_core::Aabb3D ahead{
        game_core::Vec3f{-0.4F, 0.0F, -2.4F},
        game_core::Vec3f{0.4F, 1.8F, -1.6F}};
    // Target positioned near +45 deg right-front edge (inside 55 deg half-angle) hits cleanly.
    const game_core::Aabb3D cone_edge{
        game_core::Vec3f{1.2F, 0.0F, -1.8F},
        game_core::Vec3f{1.8F, 1.8F, -1.2F}};
    // Target directly to the right (+X, 90 deg > 55 deg) misses cleanly.
    const game_core::Aabb3D side_outside{
        game_core::Vec3f{1.5F, 0.0F, -0.3F},
        game_core::Vec3f{2.3F, 1.8F, 0.3F}};
    // Target directly behind (+Z) misses cleanly.
    const game_core::Aabb3D behind{
        game_core::Vec3f{-0.4F, 0.0F, 1.2F},
        game_core::Vec3f{0.4F, 1.8F, 2.0F}};
    // Target straight ahead but beyond 2.8 m reach misses cleanly.
    const game_core::Aabb3D out_of_range{
        game_core::Vec3f{-0.4F, 0.0F, -3.7F},
        game_core::Vec3f{0.4F, 1.8F, -2.9F}};
    // Target straight ahead within range but elevated above max_y misses cleanly.
    const game_core::Aabb3D too_high{
        game_core::Vec3f{-0.4F, 2.4F, -2.2F},
        game_core::Vec3f{0.4F, 4.2F, -1.4F}};

    ok = check(
             game_core::melee_arc_hits_aabb(origin, 0.0F, kRange, kHalfAngle, kMinY, kMaxY, ahead) &&
                 game_core::melee_arc_hits_aabb(origin, 0.0F, kRange, kHalfAngle, kMinY, kMaxY, cone_edge),
             "melee_arc_hits_aabb registers straight-ahead and edge-of-cone hits") &&
         ok;

    ok = check(
             (!game_core::melee_arc_hits_aabb(origin, 0.0F, kRange, kHalfAngle, kMinY, kMaxY, side_outside)) &&
                 (!game_core::melee_arc_hits_aabb(origin, 0.0F, kRange, kHalfAngle, kMinY, kMaxY, behind)) &&
                 (!game_core::melee_arc_hits_aabb(origin, 0.0F, kRange, kHalfAngle, kMinY, kMaxY, out_of_range)) &&
                 (!game_core::melee_arc_hits_aabb(origin, 0.0F, kRange, kHalfAngle, kMinY, kMaxY, too_high)),
             "melee_arc_hits_aabb misses outside cone, behind caster, beyond reach, and above slab") &&
         ok;

    return ok;
}

/**
 * @brief Verifies melee_box_hits_aabb along cardinal (-Z) and 45-degree diagonal thrust yaws.
 *
 * @return true if all oriented thrust corridor assertions pass; false otherwise.
 */
[[nodiscard]] bool test_melee_box_hits_aabb() noexcept {
    bool ok{true};
    const game_core::Vec3f origin{0.0F, 0.0F, 0.0F};
    // 5.2 m length and 0.55 m half-width mirror full-charge ChargedThrust corridor geometry.
    constexpr float kLength{5.2F};
    constexpr float kHalfWidth{0.55F};
    constexpr float kMinY{-0.2F};
    constexpr float kMaxY{2.0F};

    // Cardinal -Z yaw (0.0F): ahead hit, side miss, behind miss, beyond length miss, height miss.
    const game_core::Aabb3D ahead_hit{
        game_core::Vec3f{-0.4F, 0.0F, -4.8F},
        game_core::Vec3f{0.4F, 1.8F, -4.0F}};
    const game_core::Aabb3D side_miss{
        game_core::Vec3f{1.1F, 0.0F, -3.0F},
        game_core::Vec3f{1.9F, 1.8F, -2.2F}};
    const game_core::Aabb3D behind_miss{
        game_core::Vec3f{-0.4F, 0.0F, 0.2F},
        game_core::Vec3f{0.4F, 1.8F, 1.0F}};
    const game_core::Aabb3D beyond_miss{
        game_core::Vec3f{-0.4F, 0.0F, -6.1F},
        game_core::Vec3f{0.4F, 1.8F, -5.3F}};
    const game_core::Aabb3D height_miss{
        game_core::Vec3f{-0.4F, 2.5F, -3.0F},
        game_core::Vec3f{0.4F, 4.0F, -2.2F}};

    ok = check(
             game_core::melee_box_hits_aabb(origin, 0.0F, kLength, kHalfWidth, kMinY, kMaxY, ahead_hit) &&
                 (!game_core::melee_box_hits_aabb(origin, 0.0F, kLength, kHalfWidth, kMinY, kMaxY, side_miss)) &&
                 (!game_core::melee_box_hits_aabb(origin, 0.0F, kLength, kHalfWidth, kMinY, kMaxY, behind_miss)) &&
                 (!game_core::melee_box_hits_aabb(origin, 0.0F, kLength, kHalfWidth, kMinY, kMaxY, beyond_miss)) &&
                 (!game_core::melee_box_hits_aabb(origin, 0.0F, kLength, kHalfWidth, kMinY, kMaxY, height_miss)),
             "melee_box_hits_aabb handles cardinal -Z hit and side/behind/beyond/height misses") &&
         ok;

    // 45 deg (+pi/4) yaw points forward along (-0.7071, 0, -0.7071): verify diagonal SAT accuracy.
    constexpr float kQuarterPi{0.25F * game_core::kPi};
    const game_core::Aabb3D diag_hit{
        game_core::Vec3f{-3.2F, 0.0F, -3.2F},
        game_core::Vec3f{-2.6F, 1.8F, -2.6F}};
    const game_core::Aabb3D diag_side_miss{
        game_core::Vec3f{-0.3F, 0.0F, -3.5F},
        game_core::Vec3f{0.3F, 1.8F, -2.9F}};
    ok = check(
             game_core::melee_box_hits_aabb(origin, kQuarterPi, kLength, kHalfWidth, kMinY, kMaxY, diag_hit) &&
                 (!game_core::melee_box_hits_aabb(origin, kQuarterPi, kLength, kHalfWidth, kMinY, kMaxY, diag_side_miss)),
             "melee_box_hits_aabb resolves rotated 45-degree diagonal corridor accurately via SAT") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_combat_skills CTest suite.
 *
 * @return 0 if all test groups pass; 1 if any assertion fails.
 */
int main() {
    // Run every test group unconditionally so all failures report in a single pass.
    bool all_ok{true};
    all_ok = test_skill_catalog_and_validation() && all_ok;
    all_ok = test_sphere_intersects_aabb() && all_ok;
    all_ok = test_melee_arc_hits_aabb() && all_ok;
    all_ok = test_melee_box_hits_aabb() && all_ok;
    return all_ok ? 0 : 1;
}
