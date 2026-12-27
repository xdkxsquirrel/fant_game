#include "combat_skills.hpp"

#include <array>
#include <cmath>

namespace game_core {

namespace {

// 0.5F computes exact box midpoints and half-extents without double promotion.
constexpr float kHalfFactor{0.5F};

// 1.0e-12F squared distance threshold detects coincident origin/target points safely without sqrt(0).
constexpr float kZeroDistanceSq{1.0e-12F};

// Starter skill 1 (QuickSlash): crisp 110-deg horizontal front sweep at full movement speed (1.0x).
constexpr SkillDefinition kQuickSlashDef{
    SkillId::QuickSlash,
    SkillShape::MeleeArc,
    false,  // Fixed fast windup rather than hold-to-charge.
    0.0F,   // No minimum charge duration.
    0.06F,  // 60 ms brisk windup anticipates the swing without feeling sluggish.
    0.14F,  // 140 ms active sweep window makes slash timing clear and responsive.
    0.12F,  // 120 ms follow-through recovery before next action.
    0.45F,  // 450 ms cooldown supports rhythmic primary melee combos.
    1.0F,   // 1.0x keeps full movement speed while executing a quick light slash.
    true,   // Allow Shift sprint to continue smoothly through a light slash.
    20.0F,  // 20 base damage (~7 hits to defeat a 140 HP Striker).
    1.0F,   // Uncharged skill keeps constant damage.
    2.8F,   // 2.8 m arc reach comfortably clears melee spacing around 0.4 m colliders.
    1.0F,   // Uncharged skill keeps constant reach.
    0.96F,  // 0.96 rad (~55 deg half-angle = 110 deg wide sweep).
    0.0F,   // Unused by MeleeArc.
    0.0F,   // Unused by MeleeArc.
    0.0F,   // Unused by MeleeArc.
    0.0F,   // Unused by MeleeArc.
    0.0F    // No i-frames on melee slash.
};

// Starter skill 2 (ChargedThrust): hold-to-charge piercing corridor with 0.45x heavy move slow.
constexpr SkillDefinition kChargedThrustDef{
    SkillId::ChargedThrust,
    SkillShape::MeleeBox,
    true,   // Hold key 2 to charge up reach and damage; release early after min_charge.
    0.25F,  // 250 ms minimum hold prevents accidental tap misfires.
    1.00F,  // 1.0 s full charge delivers high-risk, high-reward commitment.
    0.16F,  // 160 ms active thrust window renders a crisp corridor flash.
    0.22F,  // 220 ms recovery balances the strong damage and reach.
    2.50F,  // 2.5 s cooldown paces heavy thrust usage.
    0.45F,  // 0.45x slows movement significantly while charging a heavy thrust.
    false,  // Disable Shift sprinting while charging a heavy skill.
    28.0F,  // 28 base damage on minimum charge release.
    2.3F,   // 2.3x scales full-charge thrust to 64.4 damage.
    3.2F,   // 3.2 m base thrust corridor reach.
    1.625F, // 1.625x extends full-charge thrust reach from 3.2 m to 5.2 m.
    0.0F,   // Unused by MeleeBox.
    0.55F,  // 0.55 m half-width (1.1 m total thrust corridor width).
    0.0F,   // Unused by MeleeBox.
    0.0F,   // Unused by MeleeBox.
    0.0F,   // Unused by MeleeBox.
    0.0F    // No i-frames on heavy thrust.
};

// Starter skill 3 (RangedBolt): moving-cast linear skill-shot projectile with 0.75x moderate slow.
constexpr SkillDefinition kRangedBoltDef{
    SkillId::RangedBolt,
    SkillShape::Projectile,
    false,  // Fixed 0.40 s moving cast time.
    0.0F,   // No minimum hold charge.
    0.40F,  // 400 ms cast bar tests moving-cast feel cleanly.
    0.08F,  // 80 ms launch frame emits the bolt.
    0.15F,  // 150 ms recovery after releasing the projectile.
    1.20F,  // 1.2 s cooldown paces ranged bolts cleanly.
    0.75F,  // 0.75x applies a moderate cast slow while letting players strafe.
    false,  // Disable Shift sprinting during spell casting.
    30.0F,  // 30 damage rewards landing a manually aimed linear bolt.
    1.0F,   // Fixed cast uses constant damage.
    0.0F,   // Range is governed by projectile_speed_mps * projectile_lifetime_seconds.
    1.0F,   // Unused by Projectile.
    0.0F,   // Unused by Projectile.
    0.30F,  // 0.30 m sphere collision radius (0.60 m visual diameter).
    26.0F,  // 26 m/s crosses 13 m in 0.5 s for crisp aim-leading feel.
    2.0F,   // 2.0 s lifetime yields 52 m maximum travel distance across the 60 m arena.
    0.0F,   // Unused by Projectile.
    0.0F    // No i-frames on ranged bolt.
};

// Starter skill 4 (DodgeDash): instant directional burst (~3.85 m) with 220 ms i-frames.
constexpr SkillDefinition kDodgeDashDef{
    SkillId::DodgeDash,
    SkillShape::SelfDash,
    false,  // Instant trigger with zero cast bar.
    0.0F,   // No charge minimum.
    0.0F,   // 0 s cast time triggers immediately on press.
    0.22F,  // 220 ms active burst covers ~3.85 m at 17.5 m/s, clearing 2.6 m enemy AoEs.
    0.08F,  // 80 ms brief landing recovery.
    2.00F,  // 2.0 s cooldown prevents infinite dodge spamming.
    1.0F,   // Full speed baseline (velocity overridden during Active).
    false,  // Sprint suppressed during dash override.
    0.0F,   // Utility mobility skill deals zero direct damage.
    1.0F,   // Constant scaling.
    0.0F,   // Unused by SelfDash.
    1.0F,   // Constant scaling.
    0.0F,   // Unused by SelfDash.
    0.0F,   // Unused by SelfDash.
    0.0F,   // Unused by SelfDash.
    0.0F,   // Unused by SelfDash.
    17.5F,  // 17.5 m/s burst moves 0.29 m/tick at 60 Hz (< 0.40 m half-width, zero tunneling).
    0.22F   // 220 ms i-frames match active burst duration for fair dodge timing.
};

/**
 * @brief Checks whether all three components of a Vec3f are finite numbers.
 *
 * @param vec Vector to check.
 * @return true if x, y, and z are finite; false otherwise.
 */
[[nodiscard]] bool is_finite_vec3(const Vec3f& vec) noexcept {
    return std::isfinite(vec.x) && std::isfinite(vec.y) && std::isfinite(vec.z);
}

/**
 * @brief Precomputed 2D horizontal circular sector parameters in XZ space.
 */
struct XzSector {
    Vec2f origin{0.0F, 0.0F};     ///< Sector apex (x, z) coordinates in meters.
    Vec2f forward{0.0F, -1.0F};   ///< Unit horizontal bisector direction (x, z).
    float range_sq{0.0F};         ///< Squared sector radius (range_meters^2).
    float cos_half_angle{1.0F};   ///< Cosine of half_angle_radians.
};

/**
 * @brief Checks whether a 2D point (x, z) lies inside an XZ circular sector.
 *
 * @param sector Precomputed horizontal sector apex, bisector, squared radius, and cone cosine.
 * @param point Candidate 2D point (x = world X, y = world Z).
 * @return true if point lies within distance <= range and angle <= half_angle; false otherwise.
 */
[[nodiscard]] bool point_in_xz_sector(const XzSector& sector, const Vec2f& point) noexcept {
    const float dx{point.x - sector.origin.x};
    const float dz{point.y - sector.origin.y};
    const float dist_sq{(dx * dx) + (dz * dz)};
    // Reject points strictly outside the circular reach radius.
    if ((!std::isfinite(dist_sq)) || (dist_sq > sector.range_sq)) {
        return false;
    }

    // Coincident apex point lies inside any valid forward sector.
    if (dist_sq <= kZeroDistanceSq) {
        return true;
    }

    const float dot_fwd{(dx * sector.forward.x) + (dz * sector.forward.y)};
    return dot_fwd >= (sector.cos_half_angle * std::sqrt(dist_sq));
}

/**
 * @brief Validates all floating-point fields in SkillDefinition are finite numbers.
 *
 * @param def SkillDefinition to inspect.
 * @return true if every floating-point field is finite; false otherwise.
 */
[[nodiscard]] bool all_skill_floats_finite(const SkillDefinition& def) noexcept {
    return std::isfinite(def.min_charge_seconds) && std::isfinite(def.max_cast_seconds) &&
           std::isfinite(def.active_seconds) && std::isfinite(def.recovery_seconds) &&
           std::isfinite(def.cooldown_seconds) &&
           std::isfinite(def.cast_move_speed_multiplier) && std::isfinite(def.base_damage) &&
           std::isfinite(def.max_charge_damage_multiplier) && std::isfinite(def.range_meters) &&
           std::isfinite(def.max_charge_range_multiplier) &&
           std::isfinite(def.half_angle_radians) && std::isfinite(def.half_width_meters) &&
           std::isfinite(def.projectile_speed_mps) &&
           std::isfinite(def.projectile_lifetime_seconds) &&
           std::isfinite(def.dash_speed_mps) && std::isfinite(def.iframe_seconds);
}

}  // namespace

/**
 * @brief Returns the canonical read-only starter SkillDefinition for a given SkillId.
 *
 * @param id Starter skill identifier.
 * @return Const reference to the statically allocated SkillDefinition.
 */
const SkillDefinition& get_skill_definition(const SkillId id) noexcept {
    // Dispatch exhaustively across all starter skills without hiding missing cases via default.
    switch (id) {
        case SkillId::QuickSlash:
            return kQuickSlashDef;
        case SkillId::ChargedThrust:
            return kChargedThrustDef;
        case SkillId::RangedBolt:
            return kRangedBoltDef;
        case SkillId::DodgeDash:
            return kDodgeDashDef;
    }
    return kQuickSlashDef;
}

/**
 * @brief Validates that every timing, speed-scale, damage, and shape dimension is physically valid.
 *
 * @param def SkillDefinition to validate.
 * @return ErrorCode::Ok if all fields are finite and satisfy shape invariants;
 *         ErrorCode::InvalidArgument otherwise.
 */
ErrorCode validate_skill_definition(const SkillDefinition& def) noexcept {
    // Reject NaN/Inf fields before checking numeric ranges.
    if (!all_skill_floats_finite(def)) {
        return ErrorCode::InvalidArgument;
    }

    // Validate shared timing, speed-scale, damage, and charge invariants.
    const bool valid_common{
        (def.min_charge_seconds >= 0.0F) && (def.max_cast_seconds >= def.min_charge_seconds) &&
        (def.active_seconds > 0.0F) && (def.recovery_seconds >= 0.0F) &&
        (def.cooldown_seconds >= 0.0F) && (def.cast_move_speed_multiplier >= 0.0F) &&
        (def.cast_move_speed_multiplier <= kMaxSkillMoveSpeedMultiplier) &&
        (def.base_damage >= 0.0F) && (def.max_charge_damage_multiplier >= 1.0F) &&
        (def.max_charge_range_multiplier >= 1.0F) && (def.iframe_seconds >= 0.0F) &&
        ((!def.hold_to_charge) || (def.max_cast_seconds > 0.0F))};
    if (!valid_common) {
        return ErrorCode::InvalidArgument;
    }

    // Validate geometry or motion parameters specific to the selected SkillShape.
    switch (def.shape) {
        case SkillShape::MeleeArc:
            return ((def.range_meters > 0.0F) && (def.half_angle_radians > 0.0F) &&
                    (def.half_angle_radians <= kPi))
                       ? ErrorCode::Ok
                       : ErrorCode::InvalidArgument;
        case SkillShape::MeleeBox:
            return ((def.range_meters > 0.0F) && (def.half_width_meters > 0.0F))
                       ? ErrorCode::Ok
                       : ErrorCode::InvalidArgument;
        case SkillShape::Projectile:
            return ((def.half_width_meters > 0.0F) && (def.projectile_speed_mps > 0.0F) &&
                    (def.projectile_lifetime_seconds > 0.0F))
                       ? ErrorCode::Ok
                       : ErrorCode::InvalidArgument;
        case SkillShape::SelfDash:
            return (def.dash_speed_mps > 0.0F) ? ErrorCode::Ok : ErrorCode::InvalidArgument;
    }

    return ErrorCode::InvalidArgument;
}

/**
 * @brief Maps a zero-based hotbar slot index [0, 3] to its corresponding starter SkillId.
 *
 * @param slot_index Zero-based hotbar index (0 = key 1 .. 3 = key 4).
 * @return Matching SkillId if slot_index < 4U; std::nullopt otherwise.
 */
std::optional<SkillId> skill_id_from_slot(const std::size_t slot_index) noexcept {
    // Map hotbar indices 0..3 explicitly to keys 1..4 without relying on unchecked enum casts.
    switch (slot_index) {
        case 0U:
            return SkillId::QuickSlash;
        case 1U:
            return SkillId::ChargedThrust;
        case 2U:
            return SkillId::RangedBolt;
        case 3U:
            return SkillId::DodgeDash;
        default:
            return std::nullopt;
    }
}

/**
 * @brief Tests exact overlap between a 3D sphere and an axis-aligned 3D bounding box.
 *
 * @param center World-space sphere center in meters.
 * @param radius Non-negative sphere radius in meters.
 * @param box Target axis-aligned 3D bounding box.
 * @return true if inputs are valid and the sphere touches or overlaps box; false otherwise.
 */
bool sphere_intersects_aabb(
    const Vec3f& center,
    const float radius,
    const Aabb3D& box) noexcept {
    // Reject non-finite centers, negative/non-finite radii, or inverted/invalid target boxes.
    if ((!is_finite_vec3(center)) || (!std::isfinite(radius)) || (radius < 0.0F) ||
        (!aabb_is_valid(box))) {
        return false;
    }

    // Clamp sphere center onto box extents to obtain the closest point on or inside box.
    const float cx{clamp_float(center.x, box.min.x, box.max.x)};
    const float cy{clamp_float(center.y, box.min.y, box.max.y)};
    const float cz{clamp_float(center.z, box.min.z, box.max.z)};
    const float dx{center.x - cx};
    const float dy{center.y - cy};
    const float dz{center.z - cz};
    const float dist_sq{(dx * dx) + (dy * dy) + (dz * dz)};
    const float rad_sq{radius * radius};
    return std::isfinite(dist_sq) && std::isfinite(rad_sq) && (dist_sq <= rad_sq);
}

/**
 * @brief Tests whether a horizontal melee arc (circular sector in XZ with Y slab) hits an Aabb3D.
 *
 * @param origin Caster horizontal origin in world space (meters).
 * @param aim_yaw_radians Center yaw of the slash around +Y (0.0F aims along -Z).
 * @param range_meters Maximum slash radius in meters (> 0).
 * @param half_angle_radians Half-cone angular spread in (0, kPi] radians.
 * @param min_y Minimum vertical hit elevation in meters.
 * @param max_y Maximum vertical hit elevation in meters (>= min_y).
 * @param target_box Target entity's axis-aligned 3D bounding box.
 * @return true if inputs are valid and the melee arc overlaps target_box; false otherwise.
 */
bool melee_arc_hits_aabb(
    const Vec3f& origin,
    const float aim_yaw_radians,
    const float range_meters,
    const float half_angle_radians,
    const float min_y,
    const float max_y,
    const Aabb3D& target_box) noexcept {
    // Validate origin, sector dimensions, vertical slab bounds, and target AABB.
    if ((!is_finite_vec3(origin)) || (!std::isfinite(aim_yaw_radians)) ||
        (!std::isfinite(range_meters)) || (!std::isfinite(half_angle_radians)) ||
        (!std::isfinite(min_y)) || (!std::isfinite(max_y)) || (range_meters <= 0.0F) ||
        (half_angle_radians <= 0.0F) || (half_angle_radians > kPi) || (min_y > max_y) ||
        (!aabb_is_valid(target_box))) {
        return false;
    }

    // Reject targets strictly above or below the horizontal slash slab.
    if ((target_box.max.y < min_y) || (target_box.min.y > max_y)) {
        return false;
    }

    // Reject targets whose closest XZ point lies outside the circular slash radius.
    const float closest_x{clamp_float(origin.x, target_box.min.x, target_box.max.x)};
    const float closest_z{clamp_float(origin.z, target_box.min.z, target_box.max.z)};
    const float dx_c{closest_x - origin.x};
    const float dz_c{closest_z - origin.z};
    const float range_sq{range_meters * range_meters};
    if (((dx_c * dx_c) + (dz_c * dz_c)) > range_sq) {
        return false;
    }

    // Test closest point, XZ box center, and all four corners against the circular sector.
    const Vec3f fwd{yaw_forward_xz(aim_yaw_radians)};
    const XzSector sector{
        Vec2f{origin.x, origin.z},
        Vec2f{fwd.x, fwd.z},
        range_sq,
        std::cos(half_angle_radians)};
    const float center_x{(target_box.min.x + target_box.max.x) * kHalfFactor};
    const float center_z{(target_box.min.z + target_box.max.z) * kHalfFactor};
    const std::array<Vec2f, 6U> sample_points{{
        Vec2f{closest_x, closest_z},
        Vec2f{center_x, center_z},
        Vec2f{target_box.min.x, target_box.min.z},
        Vec2f{target_box.max.x, target_box.min.z},
        Vec2f{target_box.min.x, target_box.max.z},
        Vec2f{target_box.max.x, target_box.max.z}}};
    for (const Vec2f& pt : sample_points) {
        if (point_in_xz_sector(sector, pt)) {
            return true;
        }
    }

    // Finally test bisector and both cone boundary rays against the flattened XZ footprint.
    const Aabb3D flat_box{
        Vec3f{target_box.min.x, 0.0F, target_box.min.z},
        Vec3f{target_box.max.x, 0.0F, target_box.max.z}};
    const Vec3f flat_origin{origin.x, 0.0F, origin.z};
    const std::array<Vec3f, 3U> sector_rays{{
        fwd,
        yaw_forward_xz(aim_yaw_radians - half_angle_radians),
        yaw_forward_xz(aim_yaw_radians + half_angle_radians)}};
    for (const Vec3f& dir : sector_rays) {
        if (ray_intersects_aabb(Ray3D{flat_origin, dir}, flat_box, range_meters).has_value()) {
            return true;
        }
    }

    return false;
}

/**
 * @brief Tests whether an oriented horizontal melee thrust box overlaps a target Aabb3D via 2D SAT.
 *
 * @param origin Caster origin at the back center of the thrust corridor (meters).
 * @param aim_yaw_radians Forward yaw of the thrust corridor around +Y (0.0F aims along -Z).
 * @param length_meters Forward corridor reach in meters (> 0).
 * @param half_width_meters Half lateral width of the thrust corridor in meters (> 0).
 * @param min_y Minimum vertical hit elevation in meters.
 * @param max_y Maximum vertical hit elevation in meters (>= min_y).
 * @param target_box Target entity's axis-aligned 3D bounding box.
 * @return true if inputs are valid and the oriented box overlaps target_box; false otherwise.
 */
bool melee_box_hits_aabb(
    const Vec3f& origin,
    const float aim_yaw_radians,
    const float length_meters,
    const float half_width_meters,
    const float min_y,
    const float max_y,
    const Aabb3D& target_box) noexcept {
    // Validate origin, corridor dimensions, vertical slab bounds, and target AABB.
    if ((!is_finite_vec3(origin)) || (!std::isfinite(aim_yaw_radians)) ||
        (!std::isfinite(length_meters)) || (!std::isfinite(half_width_meters)) ||
        (!std::isfinite(min_y)) || (!std::isfinite(max_y)) || (length_meters <= 0.0F) ||
        (half_width_meters <= 0.0F) || (min_y > max_y) || (!aabb_is_valid(target_box))) {
        return false;
    }

    // Reject targets outside the thrust corridor's vertical elevation slab.
    if ((target_box.max.y < min_y) || (target_box.min.y > max_y)) {
        return false;
    }

    // Construct OBB center/axes (fwd, right) and AABB center/half-extents on the XZ plane.
    const Vec3f fwd{yaw_forward_xz(aim_yaw_radians)};
    const Vec3f right{yaw_right_xz(aim_yaw_radians)};
    const float half_len{length_meters * kHalfFactor};
    const float obb_cx{origin.x + (fwd.x * half_len)};
    const float obb_cz{origin.z + (fwd.z * half_len)};

    const float aabb_cx{(target_box.min.x + target_box.max.x) * kHalfFactor};
    const float aabb_cz{(target_box.min.z + target_box.max.z) * kHalfFactor};
    const float aabb_hx{(target_box.max.x - target_box.min.x) * kHalfFactor};
    const float aabb_hz{(target_box.max.z - target_box.min.z) * kHalfFactor};
    const float dx{aabb_cx - obb_cx};
    const float dz{aabb_cz - obb_cz};

    // Axis 1 & 2: Project both boxes onto world X and world Z separating axes.
    const float obb_proj_x{(half_len * std::fabs(fwd.x)) + (half_width_meters * std::fabs(right.x))};
    if (std::fabs(dx) > (aabb_hx + obb_proj_x)) {
        return false;
    }
    const float obb_proj_z{(half_len * std::fabs(fwd.z)) + (half_width_meters * std::fabs(right.z))};
    if (std::fabs(dz) > (aabb_hz + obb_proj_z)) {
        return false;
    }

    // Axis 3 & 4: Project both boxes onto the thrust corridor's forward and right axes.
    const float aabb_proj_fwd{(aabb_hx * std::fabs(fwd.x)) + (aabb_hz * std::fabs(fwd.z))};
    if (std::fabs((dx * fwd.x) + (dz * fwd.z)) > (half_len + aabb_proj_fwd)) {
        return false;
    }
    const float aabb_proj_right{(aabb_hx * std::fabs(right.x)) + (aabb_hz * std::fabs(right.z))};
    if (std::fabs((dx * right.x) + (dz * right.z)) > (half_width_meters + aabb_proj_right)) {
        return false;
    }

    // Overlap held on all four 2D separating axes plus the vertical Y slab.
    return true;
}

}  // namespace game_core
