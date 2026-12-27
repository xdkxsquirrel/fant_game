#ifndef FANT_GAME_GAME_CORE_COMBAT_SKILLS_HPP
#define FANT_GAME_GAME_CORE_COMBAT_SKILLS_HPP

#include "math_3d.hpp"
#include "types.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace game_core {

// 2.0F upper bound mirrors arena_physics_3d::kMaxMovementSpeedMultiplier so skill definitions
// can express full speed (1.0F), cast slows (< 1.0F), or modest haste buffs safely.
inline constexpr float kMaxSkillMoveSpeedMultiplier{2.0F};

/**
 * @brief Identifiers for the starter pure skill-shot combat kit (keys 1-4).
 */
enum class SkillId : std::uint8_t {
    QuickSlash = 0U,    ///< Key 1: Fast wide horizontal melee arc sweep at full move speed.
    ChargedThrust = 1U, ///< Key 2: Hold-to-charge piercing corridor thrust with heavy move slow.
    RangedBolt = 2U,    ///< Key 3: Moving-cast linear projectile bolt with moderate move slow.
    DodgeDash = 3U      ///< Key 4: Instant directional mobility dash with brief i-frames.
};

/**
 * @brief Geometric delivery shape governing how a skill resolves hitboxes or movement.
 */
enum class SkillShape : std::uint8_t {
    MeleeArc = 0U,   ///< Horizontal circular sector sweep centered on the caster.
    MeleeBox = 1U,   ///< Oriented rectangular thrust corridor extending forward from caster.
    Projectile = 2U, ///< Linear free-flying sphere projectile (zero homing).
    SelfDash = 3U    ///< Self-targeted directional burst dash with optional invulnerability frames.
};

/**
 * @brief Execution phase of the player's deterministic combat action state machine.
 */
enum class CastPhase : std::uint8_t {
    Idle = 0U,     ///< No active skill; ready to trigger off-cooldown actions.
    Charging = 1U, ///< Moving windup, cast bar, or hold-to-charge window before skill release.
    Active = 2U,   ///< Hitbox active, projectile spawned, or dash burst velocity applied.
    Recovery = 3U  ///< Brief follow-through window before returning to Idle.
};

/**
 * @brief Data-driven skill descriptor governing timings, moving-cast speed scaling, and geometry.
 *
 * Every numeric field is explicitly initialized so future skills can be authored purely as
 * static value records without changing combat state-machine code.
 */
struct SkillDefinition {
    SkillId id{SkillId::QuickSlash};             ///< Canonical identifier for this skill.
    SkillShape shape{SkillShape::MeleeArc};      ///< Geometric delivery / resolution primitive.
    bool hold_to_charge{false};                  ///< True if holding key scales power/reach up to max_cast.
    float min_charge_seconds{0.0F};              ///< Minimum hold time before early release (s).
    float max_cast_seconds{0.0F};                ///< Cast time or maximum charge duration (s).
    // 0.10 s default active window keeps unconfigured descriptors valid for validation checks.
    float active_seconds{0.10F};                 ///< Active hitbox or dash duration (s).
    float recovery_seconds{0.0F};                ///< Post-active follow-through duration (s).
    float cooldown_seconds{0.0F};                ///< Cooldown timer started on skill execution (s).
    // 1.0F preserves unmodified run speed when casting unless a skill specifies a slow.
    float cast_move_speed_multiplier{1.0F};      ///< Run speed multiplier during Charging [0, 2].
    bool allow_sprint_while_casting{false};      ///< Whether Shift sprint stays enabled in Charging.
    float base_damage{0.0F};                     ///< Base damage at 0% charge (or uncharged cast).
    // 1.0F multiplier keeps uncharged skills at constant base_damage across charge ratios.
    float max_charge_damage_multiplier{1.0F};    ///< Damage multiplier reached at 100% charge (>= 1).
    float range_meters{0.0F};                    ///< Base melee reach/length in meters.
    // 1.0F multiplier keeps uncharged skills at constant range_meters across charge ratios.
    float max_charge_range_multiplier{1.0F};     ///< Reach multiplier reached at 100% charge (>= 1).
    float half_angle_radians{0.0F};              ///< Half-cone angle in radians for MeleeArc.
    float half_width_meters{0.0F};               ///< Half-width for MeleeBox or radius for Projectile.
    float projectile_speed_mps{0.0F};            ///< Linear travel speed for Projectile skills (m/s).
    float projectile_lifetime_seconds{0.0F};     ///< Maximum flight duration for Projectile skills (s).
    float dash_speed_mps{0.0F};                  ///< Horizontal burst speed for SelfDash skills (m/s).
    float iframe_seconds{0.0F};                  ///< Invulnerability window granted on launch (s).
};

/**
 * @brief Returns the canonical read-only starter SkillDefinition for a given SkillId.
 *
 * @param id Starter skill identifier.
 * @return Const reference to the statically allocated SkillDefinition.
 */
[[nodiscard]] const SkillDefinition& get_skill_definition(SkillId id) noexcept;

/**
 * @brief Validates that every timing, speed-scale, damage, and shape dimension is physically valid.
 *
 * @param def SkillDefinition to validate.
 * @return ErrorCode::Ok if all fields are finite and satisfy shape invariants;
 *         ErrorCode::InvalidArgument otherwise.
 */
[[nodiscard]] ErrorCode validate_skill_definition(const SkillDefinition& def) noexcept;

/**
 * @brief Maps a zero-based hotbar slot index [0, 3] to its corresponding starter SkillId.
 *
 * @param slot_index Zero-based hotbar index (0 = key 1 .. 3 = key 4).
 * @return Matching SkillId if slot_index < 4U; std::nullopt otherwise.
 */
[[nodiscard]] std::optional<SkillId> skill_id_from_slot(std::size_t slot_index) noexcept;

/**
 * @brief Tests exact overlap between a 3D sphere and an axis-aligned 3D bounding box.
 *
 * Computes the closest point on box to center and compares squared Euclidean distance against
 * radius^2 without division or square root.
 *
 * @param center World-space sphere center in meters.
 * @param radius Non-negative sphere radius in meters.
 * @param box Target axis-aligned 3D bounding box.
 * @return true if inputs are valid and the sphere touches or overlaps box; false otherwise.
 */
[[nodiscard]] bool sphere_intersects_aabb(
    const Vec3f& center,
    float radius,
    const Aabb3D& box) noexcept;

/**
 * @brief Tests whether a horizontal melee arc (circular sector in XZ with Y slab) hits an Aabb3D.
 *
 * Combines vertical overlap, closest-point radius rejection, interior/corner sector containment,
 * and center/boundary ray intersection against the target's XZ footprint for exact pure skill-shot
 * melee resolution.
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
[[nodiscard]] bool melee_arc_hits_aabb(
    const Vec3f& origin,
    float aim_yaw_radians,
    float range_meters,
    float half_angle_radians,
    float min_y,
    float max_y,
    const Aabb3D& target_box) noexcept;

/**
 * @brief Tests whether an oriented horizontal melee thrust box overlaps a target Aabb3D via 2D SAT.
 *
 * The thrust corridor starts at origin, extends forward along aim_yaw_radians by length_meters,
 * spans [-half_width_meters, +half_width_meters] laterally, and covers [min_y, max_y] vertically.
 * Uses exact 2D Separating Axis Theorem across world X, world Z, thrust forward, and thrust right.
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
[[nodiscard]] bool melee_box_hits_aabb(
    const Vec3f& origin,
    float aim_yaw_radians,
    float length_meters,
    float half_width_meters,
    float min_y,
    float max_y,
    const Aabb3D& target_box) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_COMBAT_SKILLS_HPP
