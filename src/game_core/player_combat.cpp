#include "player_combat.hpp"

#include <cmath>
#include <cstddef>
#include <iterator>

namespace game_core {

namespace {

// 0.65F places projectile spawns and melee hitbox origins cleanly at character chest height.
constexpr float kChestHeightFraction{0.65F};

// 0.30 m downward and 0.20 m upward slab margins keep melee swings reliable on slight steps.
constexpr float kMeleeSlabBelowFeetMeters{0.30F};
constexpr float kMeleeSlabAboveHeadMeters{0.20F};

// 40.0 m max crosshair aim raycast covers arena combat sightlines; 4.0 m min ahead of pivot
// prevents steep downward pitch from aiming behind the character's chest.
constexpr float kCrosshairAimMaxRangeMeters{40.0F};
constexpr float kCrosshairAimMinAheadMeters{4.0F};

// 1.0e-5F identifies downward-pointing crosshair rays before intersecting arena.ground_y.
constexpr float kDownwardRayEpsilon{1.0e-5F};

// 1.0e-6F classifies non-zero horizontal WASD dash intent without reacting to float noise.
constexpr float kMinIntentSquared{1.0e-6F};

// 1.0F unit step accumulates opposing digital movement flags so opposite keys cancel cleanly.
constexpr float kAxisUnitStep{1.0F};

// Hotbar slot indices corresponding to keys 1-4.
constexpr std::size_t kDodgeSlotIndex{3U};

/**
 * @brief Maps a SkillId exhaustively to its zero-based hotbar slot index [0, 3].
 *
 * @param id Starter skill identifier.
 * @return Slot index matching keys 1-4.
 */
[[nodiscard]] std::size_t slot_index_from_skill(const SkillId id) noexcept {
    // Dispatch exhaustively across all starter skills without a default case.
    switch (id) {
        case SkillId::QuickSlash:
            return 0U;
        case SkillId::ChargedThrust:
            return 1U;
        case SkillId::RangedBolt:
            return 2U;
        case SkillId::DodgeDash:
            return 3U;
    }
    return 0U;
}

/**
 * @brief Returns a mutable reference to the cooldown slot for a given SkillId safely.
 *
 * @param combat Mutable player combat state.
 * @param id Skill whose cooldown timer is accessed.
 * @return Reference to cooldowns_remaining entry.
 */
[[nodiscard]] float& skill_cooldown_ref(PlayerCombatState& combat, const SkillId id) noexcept {
    const std::size_t slot{slot_index_from_skill(id)};
    return *std::next(combat.cooldowns_remaining.begin(), static_cast<std::ptrdiff_t>(slot));
}

/**
 * @brief Decrements all skill cooldowns, health timers, and active visual remaining time.
 *
 * @param combat Mutable player combat state updated in place.
 * @param dt_seconds Validated positive timestep in seconds.
 */
void tick_combat_timers(PlayerCombatState& combat, const float dt_seconds) noexcept {
    // Advance player health hit-flash and i-frame timers.
    tick_health_timers(combat.health, dt_seconds);

    // Count down every hotbar skill cooldown clamped to 0.0F.
    for (float& cd : combat.cooldowns_remaining) {
        cd = (cd > dt_seconds) ? (cd - dt_seconds) : 0.0F;
    }

    // Count down active melee visual duration and deactivate when expired.
    if (combat.active_visual.active) {
        combat.active_visual.remaining_seconds -= dt_seconds;
        if (combat.active_visual.remaining_seconds <= 0.0F) {
            combat.active_visual.remaining_seconds = 0.0F;
            combat.active_visual.active = false;
        }
    }
}

/**
 * @brief Handles defeated player state suppression and automatic sandbox respawn at origin.
 *
 * @param combat Mutable player combat state.
 * @param player Mutable player kinematic state reset on respawn.
 * @param dt_seconds Validated positive timestep in seconds.
 * @param arena Static arena supplying ground_y respawn elevation.
 * @param out_modifier Output movement modifier zeroing horizontal speed while defeated.
 * @return true if the player remains defeated this tick (caller should skip combat actions).
 */
[[nodiscard]] bool handle_player_defeat_and_respawn(
    PlayerCombatState& combat,
    Player3DState& player,
    const float dt_seconds,
    const ArenaGeometry3D& arena,
    MovementModifier& out_modifier) noexcept {
    // Continue normal combat whenever player is alive.
    if (combat.health.alive) {
        combat.awaiting_respawn = false;
        return false;
    }

    // Initialize respawn countdown and cancel any active cast on the first tick after defeat.
    if (!combat.awaiting_respawn) {
        combat.awaiting_respawn = true;
        combat.respawn_timer_seconds = kPlayerRespawnDelaySeconds;
        combat.phase = CastPhase::Idle;
        combat.phase_elapsed_seconds = 0.0F;
        combat.charge_ratio = 0.0F;
        combat.projectile_spawned_this_cast = false;
    }

    // Suppress movement and sprint while defeated; respawn cleanly once countdown expires.
    out_modifier.speed_multiplier = 0.0F;
    out_modifier.allow_sprint = false;
    combat.respawn_timer_seconds -= dt_seconds;
    if (combat.respawn_timer_seconds > 0.0F) {
        return true;
    }

    combat.awaiting_respawn = false;
    combat.respawn_timer_seconds = 0.0F;
    combat.health.current_hp = combat.health.max_hp;
    combat.health.alive = true;
    combat.health.hit_flash_timer_seconds = 0.0F;
    combat.health.iframe_timer_seconds = 0.0F;
    combat.cooldowns_remaining.fill(0.0F);
    player.position = Vec3f{0.0F, arena.ground_y, 0.0F};
    player.velocity = Vec3f{0.0F, 0.0F, 0.0F};
    player.grounded = true;
    out_modifier = MovementModifier{};
    return false;
}

/**
 * @brief Computes unit horizontal XZ dash direction from WASD intent or camera forward fallback.
 *
 * @param input Validated player input frame for this tick.
 * @param camera_yaw_radians Active camera horizontal yaw in radians.
 * @return Normalized horizontal dash direction vector.
 */
[[nodiscard]] Vec3f compute_dash_direction(
    const InputFrame& input,
    const float camera_yaw_radians) noexcept {
    float forward_axis{0.0F};
    float right_axis{0.0F};
    // Accumulate camera-relative WASD (and LMB+RMB) axes identically to arena_physics_3d.
    if (input.move_up || (input.mouse_left_held && input.mouse_right_held)) {
        forward_axis += kAxisUnitStep;
    }
    if (input.move_down) {
        forward_axis -= kAxisUnitStep;
    }
    if (input.move_right) {
        right_axis += kAxisUnitStep;
    }
    if (input.move_left) {
        right_axis -= kAxisUnitStep;
    }

    const Vec3f cam_fwd{yaw_forward_xz(camera_yaw_radians)};
    const Vec3f cam_right{yaw_right_xz(camera_yaw_radians)};
    const Vec3f wish{
        vec3_add(vec3_scale(cam_fwd, forward_axis), vec3_scale(cam_right, right_axis))};
    const Vec3f norm_wish{normalize_vec3(wish)};
    return (vec3_length_sq(norm_wish) > kMinIntentSquared) ? norm_wish : cam_fwd;
}

/**
 * @brief Attempts to trigger DodgeDash (key 4) from Idle or cancel an active charge/recovery.
 *
 * @param combat Mutable player combat state updated in place if DodgeDash launches.
 * @param input Validated player input snapshot.
 * @param camera Active orbit camera state supplying aim yaw.
 * @param out_modifier Output MovementModifier updated with dash velocity on launch.
 * @return true if DodgeDash started this tick; false otherwise.
 */
[[nodiscard]] bool try_start_dodge_dash(
    PlayerCombatState& combat,
    const InputFrame& input,
    const OrbitCameraState& camera,
    MovementModifier& out_modifier) noexcept {
    const bool dodge_pressed{
        *std::next(input.skill_pressed.cbegin(), static_cast<std::ptrdiff_t>(kDodgeSlotIndex))};
    float& dodge_cd{skill_cooldown_ref(combat, SkillId::DodgeDash)};
    const bool can_cancel{
        (combat.phase == CastPhase::Idle) || (combat.phase == CastPhase::Charging) ||
        (combat.phase == CastPhase::Recovery)};
    // Launch DodgeDash only when key 4 pressed, off cooldown, and not mid-Active dash/swing.
    if ((!dodge_pressed) || (dodge_cd > 0.0F) || (!can_cancel)) {
        return false;
    }

    const SkillDefinition& def{get_skill_definition(SkillId::DodgeDash)};
    const Vec3f dash_dir{compute_dash_direction(input, camera.yaw_radians)};
    combat.phase = CastPhase::Active;
    combat.active_skill = SkillId::DodgeDash;
    combat.phase_elapsed_seconds = 0.0F;
    combat.charge_ratio = 0.0F;
    combat.locked_aim_yaw_radians = wrap_angle_radians(camera.yaw_radians);
    combat.dash_direction_xz = dash_dir;
    combat.projectile_spawned_this_cast = false;
    dodge_cd = def.cooldown_seconds;

    // Grant invulnerability frames matching DodgeDash's active window.
    if (def.iframe_seconds > combat.health.iframe_timer_seconds) {
        combat.health.iframe_timer_seconds = def.iframe_seconds;
    }

    out_modifier.dash_override_active = true;
    out_modifier.dash_velocity_xz = vec3_scale(dash_dir, def.dash_speed_mps);
    out_modifier.allow_sprint = false;
    return true;
}

/**
 * @brief Attempts to start an offensive skill (keys 1-3) when player combat is Idle.
 *
 * @param combat Mutable player combat state updated in place if a skill starts.
 * @param input Validated player input snapshot.
 * @param camera Active orbit camera state supplying initial aim yaw.
 * @param out_modifier Output MovementModifier updated with snap facing and cast speed.
 */
void try_start_offensive_skill(
    PlayerCombatState& combat,
    const InputFrame& input,
    const OrbitCameraState& camera,
    MovementModifier& out_modifier) noexcept {
    // Only initiate offensive skills (slots 0..2) from Idle.
    if (combat.phase != CastPhase::Idle) {
        return;
    }

    // Inspect keys 1-3 in priority order and start the first off-cooldown pressed skill.
    for (std::size_t slot{0U}; slot < kDodgeSlotIndex; ++slot) {
        const bool pressed{
            *std::next(input.skill_pressed.cbegin(), static_cast<std::ptrdiff_t>(slot))};
        const float cd{
            *std::next(combat.cooldowns_remaining.cbegin(), static_cast<std::ptrdiff_t>(slot))};
        const auto maybe_id{skill_id_from_slot(slot)};
        if ((!pressed) || (cd > 0.0F) || (!maybe_id.has_value())) {
            continue;
        }

        const SkillDefinition& def{get_skill_definition(*maybe_id)};
        combat.active_skill = *maybe_id;
        combat.phase_elapsed_seconds = 0.0F;
        combat.charge_ratio = 0.0F;
        combat.locked_aim_yaw_radians = wrap_angle_radians(camera.yaw_radians);
        combat.projectile_spawned_this_cast = false;
        combat.hit_enemies_this_swing.fill(false);

        out_modifier.snap_facing_to_camera = true;
        out_modifier.speed_multiplier = def.cast_move_speed_multiplier;
        out_modifier.allow_sprint = def.allow_sprint_while_casting;

        if (def.max_cast_seconds > 0.0F) {
            combat.phase = CastPhase::Charging;
        } else {
            combat.phase = CastPhase::Active;
            skill_cooldown_ref(combat, *maybe_id) = def.cooldown_seconds;
        }
        return;
    }
}

/**
 * @brief Resolves one active melee tick (QuickSlash arc or ChargedThrust box) against all enemies.
 *
 * @param combat Mutable player combat state tracking single-hit-per-swing flags and active_visual.
 * @param player Read-only player position.
 * @param movement_config Read-only movement config supplying player_height.
 * @param def Active SkillDefinition (QuickSlash or ChargedThrust).
 * @param enemies Mutable enemy pool checked strictly by geometric skill-shot overlap.
 */
void resolve_active_melee_skill(
    PlayerCombatState& combat,
    const Player3DState& player,
    const MovementConfig& movement_config,
    const SkillDefinition& def,
    CombatEntityPool& enemies) noexcept {
    // Compute charge-scaled damage and reach (constant base values when max_charge multipliers == 1).
    const float ratio{clamp_float(combat.charge_ratio, 0.0F, 1.0F)};
    const float dmg_scale{1.0F + ((def.max_charge_damage_multiplier - 1.0F) * ratio)};
    const float range_scale{1.0F + ((def.max_charge_range_multiplier - 1.0F) * ratio)};
    const float damage{def.base_damage * dmg_scale};
    const float reach{def.range_meters * range_scale};

    const Vec3f chest_origin{
        player.position.x,
        player.position.y + (movement_config.player_height * kChestHeightFraction),
        player.position.z};
    const float min_y{player.position.y - kMeleeSlabBelowFeetMeters};
    const float max_y{player.position.y + movement_config.player_height + kMeleeSlabAboveHeadMeters};

    // Keep active visual payload synchronized with the live hitbox geometry.
    combat.active_visual.active = true;
    combat.active_visual.shape = def.shape;
    combat.active_visual.origin = chest_origin;
    combat.active_visual.aim_yaw_radians = combat.locked_aim_yaw_radians;
    combat.active_visual.range_meters = reach;
    combat.active_visual.half_angle_radians = def.half_angle_radians;
    combat.active_visual.half_width_meters = def.half_width_meters;
    combat.active_visual.duration_seconds = def.active_seconds;
    const float remaining{def.active_seconds - combat.phase_elapsed_seconds};
    combat.active_visual.remaining_seconds = (remaining > 0.0F) ? remaining : 0.0F;

    // Test every living unhit enemy strictly by spatial arc or oriented box overlap.
    for (std::size_t i{0U}; i < enemies.enemy_count; ++i) {
        auto hit_flag_it{
            std::next(combat.hit_enemies_this_swing.begin(), static_cast<std::ptrdiff_t>(i))};
        auto enemy_it{std::next(enemies.enemies.begin(), static_cast<std::ptrdiff_t>(i))};
        if ((*hit_flag_it) || (!enemy_it->active) || (!enemy_it->health.alive)) {
            continue;
        }

        const Aabb3D target_box{compute_enemy_aabb(*enemy_it)};
        const bool is_hit{
            (def.shape == SkillShape::MeleeArc)
                ? melee_arc_hits_aabb(
                      chest_origin,
                      combat.locked_aim_yaw_radians,
                      reach,
                      def.half_angle_radians,
                      min_y,
                      max_y,
                      target_box)
                : melee_box_hits_aabb(
                      chest_origin,
                      combat.locked_aim_yaw_radians,
                      reach,
                      def.half_width_meters,
                      min_y,
                      max_y,
                      target_box)};
        if (is_hit && apply_damage(enemy_it->health, damage, kDefaultHitFlashSeconds)) {
            *hit_flag_it = true;
        }
    }
}

/**
 * @brief Advances the Charging phase, updating moving-cast speed scaling and release transitions.
 *
 * @param combat Mutable player combat state in CastPhase::Charging.
 * @param input Validated player input snapshot supplying dt_seconds and skill_held.
 * @param camera Active orbit camera state allowing continuous aim steering while charging.
 * @param out_modifier Output MovementModifier populated with per-skill speed scaling and facing lock.
 */
void step_charging_phase(
    PlayerCombatState& combat,
    const InputFrame& input,
    const OrbitCameraState& camera,
    MovementModifier& out_modifier) noexcept {
    const SkillDefinition& def{get_skill_definition(combat.active_skill)};
    combat.phase_elapsed_seconds += input.dt_seconds;
    combat.locked_aim_yaw_radians = wrap_angle_radians(camera.yaw_radians);
    combat.charge_ratio = (def.max_cast_seconds > 0.0F)
                              ? clamp_float(combat.phase_elapsed_seconds / def.max_cast_seconds, 0.0F, 1.0F)
                              : 1.0F;

    out_modifier.speed_multiplier = def.cast_move_speed_multiplier;
    out_modifier.allow_sprint = def.allow_sprint_while_casting;
    out_modifier.lock_facing_to_camera = true;

    const std::size_t slot{slot_index_from_skill(combat.active_skill)};
    const bool still_held{
        *std::next(input.skill_held.cbegin(), static_cast<std::ptrdiff_t>(slot))};
    const bool release_hold_charge{
        def.hold_to_charge && (combat.phase_elapsed_seconds >= def.min_charge_seconds) &&
        (!still_held)};
    const bool reached_full_cast{combat.phase_elapsed_seconds >= def.max_cast_seconds};

    // Transition cleanly to Active once cast completes or hold-to-charge releases past min_charge.
    if (release_hold_charge || reached_full_cast) {
        combat.phase = CastPhase::Active;
        combat.phase_elapsed_seconds = 0.0F;
        combat.projectile_spawned_this_cast = false;
        combat.hit_enemies_this_swing.fill(false);
        skill_cooldown_ref(combat, combat.active_skill) = def.cooldown_seconds;
        out_modifier.snap_facing_to_camera = true;
    }
}

/**
 * @brief Advances the Active phase for melee sweeps, linear bolt launches, and dodge dashes.
 *
 * @param combat Mutable player combat state in CastPhase::Active.
 * @param player Read-only player position.
 * @param input Validated input frame supplying dt_seconds and crosshair_cam_active.
 * @param camera Active orbit camera state for ranged aim direction.
 * @param camera_config Read-only camera tuning parameters.
 * @param arena Read-only static arena blocks for crosshair aim raycast.
 * @param movement_config Read-only movement config supplying player_height.
 * @param enemies Mutable enemy pool checked against melee hitboxes.
 * @param projectiles Mutable projectile pool receiving spawned ranged bolts.
 * @param out_modifier Output MovementModifier updated for dash override or facing lock.
 */
void step_active_phase(
    PlayerCombatState& combat,
    const Player3DState& player,
    const InputFrame& input,
    const OrbitCameraState& camera,
    const CameraConfig& camera_config,
    const ArenaGeometry3D& arena,
    const MovementConfig& movement_config,
    CombatEntityPool& enemies,
    ProjectilePool& projectiles,
    MovementModifier& out_modifier) noexcept {
    const SkillDefinition& def{get_skill_definition(combat.active_skill)};

    // Execute shape-specific active combat effect exhaustively without a default case.
    switch (def.shape) {
        case SkillShape::MeleeArc:
        case SkillShape::MeleeBox:
            out_modifier.speed_multiplier = def.cast_move_speed_multiplier;
            out_modifier.allow_sprint = def.allow_sprint_while_casting;
            out_modifier.lock_facing_to_camera = true;
            resolve_active_melee_skill(combat, player, movement_config, def, enemies);
            break;

        case SkillShape::Projectile: {
            out_modifier.speed_multiplier = def.cast_move_speed_multiplier;
            out_modifier.allow_sprint = def.allow_sprint_while_casting;
            out_modifier.lock_facing_to_camera = true;
            if (!combat.projectile_spawned_this_cast) {
                const Vec3f chest_origin{
                    player.position.x,
                    player.position.y + (movement_config.player_height * kChestHeightFraction),
                    player.position.z};
                const Vec3f aim_dir{compute_ranged_aim_direction(
                    chest_origin,
                    camera,
                    camera_config,
                    arena,
                    player.position,
                    input.crosshair_cam_active)};
                Projectile3D bolt{};
                bolt.owner_faction = EntityFaction::Player;
                bolt.position = chest_origin;
                bolt.velocity = vec3_scale(aim_dir, def.projectile_speed_mps);
                bolt.radius_meters = def.half_width_meters;
                bolt.damage = def.base_damage;
                bolt.remaining_lifetime_seconds = def.projectile_lifetime_seconds;
                (void)spawn_projectile(projectiles, bolt);
                combat.projectile_spawned_this_cast = true;
            }
            break;
        }

        case SkillShape::SelfDash:
            out_modifier.dash_override_active = true;
            out_modifier.dash_velocity_xz = vec3_scale(combat.dash_direction_xz, def.dash_speed_mps);
            out_modifier.allow_sprint = false;
            break;
    }

    combat.phase_elapsed_seconds += input.dt_seconds;
    // Transition from Active to Recovery (or directly to Idle when recovery_seconds == 0).
    if (combat.phase_elapsed_seconds >= def.active_seconds) {
        combat.phase_elapsed_seconds = 0.0F;
        combat.charge_ratio = 0.0F;
        combat.phase = (def.recovery_seconds > 0.0F) ? CastPhase::Recovery : CastPhase::Idle;
    }
}

}  // namespace

/**
 * @brief Computes the unit 3D launch direction for a manually aimed ranged skill-shot bolt.
 *
 * @param chest_origin World-space projectile spawn origin near the player's chest (m).
 * @param camera Active orbit camera state supplying yaw, pitch, and resolved spring-arm distance.
 * @param camera_config Camera tuning parameters supplying pivot_height and floor clearance.
 * @param arena Read-only static arena blocks and floor elevation for crosshair aim raycasting.
 * @param player_feet World-space player feet coordinates (m).
 * @param crosshair_cam_active True when free mouse-look crosshair mode is active.
 * @return Normalized unit 3D launch direction vector (zero auto-targeting).
 */
Vec3f compute_ranged_aim_direction(
    const Vec3f& chest_origin,
    const OrbitCameraState& camera,
    const CameraConfig& camera_config,
    const ArenaGeometry3D& arena,
    const Vec3f& player_feet,
    const bool crosshair_cam_active) noexcept {
    const Vec3f fallback_fwd{yaw_forward_xz(camera.yaw_radians)};
    // In Classic Hybrid MMO mode, keep bolts flat along horizontal camera forward.
    if (!crosshair_cam_active) {
        return fallback_fwd;
    }

    // Reconstruct camera eye and forward look ray along center crosshair.
    const Vec3f pivot{
        player_feet.x,
        player_feet.y + camera_config.pivot_height_meters,
        player_feet.z};
    const float cos_pitch{std::cos(camera.pitch_radians)};
    const float sin_pitch{std::sin(camera.pitch_radians)};
    const Vec3f arm_dir{
        std::sin(camera.yaw_radians) * cos_pitch,
        sin_pitch,
        std::cos(camera.yaw_radians) * cos_pitch};
    Vec3f eye{vec3_add(pivot, vec3_scale(arm_dir, camera.current_distance_meters))};
    const float floor_clearance_y{arena.ground_y + camera_config.min_eye_height_above_ground};
    if (eye.y < floor_clearance_y) {
        eye.y = floor_clearance_y;
    }
    const Vec3f cam_fwd{vec3_scale(arm_dir, -1.0F)};
    const Ray3D aim_ray{eye, cam_fwd};

    // Raycast forward from camera eye against static blocks and floor beyond the character pivot.
    const float min_valid_t{camera.current_distance_meters};
    const float min_clamped_t{camera.current_distance_meters + kCrosshairAimMinAheadMeters};
    const float max_ray_t{camera.current_distance_meters + kCrosshairAimMaxRangeMeters};
    float best_t{max_ray_t};
    for (std::size_t i{0U}; i < arena.block_count; ++i) {
        const auto block_it{std::next(arena.blocks.cbegin(), static_cast<std::ptrdiff_t>(i))};
        const auto hit_t{ray_intersects_aabb(aim_ray, block_it->bounds, best_t)};
        if (hit_t.has_value() && (*hit_t >= min_valid_t) && (*hit_t < best_t)) {
            best_t = *hit_t;
        }
    }
    if ((cam_fwd.y < -kDownwardRayEpsilon) && (eye.y > arena.ground_y)) {
        const float ground_t{(arena.ground_y - eye.y) / cam_fwd.y};
        if ((ground_t >= min_valid_t) && (ground_t < best_t)) {
            best_t = ground_t;
        }
    }

    const float resolved_t{clamp_float(best_t, min_clamped_t, max_ray_t)};
    const Vec3f aim_point{vec3_add(eye, vec3_scale(cam_fwd, resolved_t))};
    const Vec3f dir{normalize_vec3(vec3_sub(aim_point, chest_origin))};
    return (vec3_length_sq(dir) > kMinIntentSquared) ? dir : fallback_fwd;
}

/**
 * @brief Steps the deterministic player skill-shot combat state machine by one fixed tick.
 *
 * @param combat Mutable player combat state updated in place.
 * @param player Mutable player kinematic state (reset to origin on respawn).
 * @param input Validated fixed-size player input snapshot for this tick.
 * @param camera Read-only active orbit camera state supplying aim yaw/pitch/distance.
 * @param camera_config Read-only camera tuning parameters.
 * @param arena Read-only static arena geometry for aim raycast and respawn ground elevation.
 * @param movement_config Read-only movement/collider tuning supplying player height.
 * @param enemies Mutable enemy pool checked against melee skill-shot hitboxes.
 * @param projectiles Mutable projectile pool receiving spawned ranged skill-shot bolts.
 * @param out_movement_modifier Output MovementModifier consumed by step_player_movement_3d().
 * @return ErrorCode::Ok on success, or ErrorCode::InvalidArgument on invalid inputs/configs/pools.
 */
ErrorCode step_player_combat(
    PlayerCombatState& combat,
    Player3DState& player,
    const InputFrame& input,
    const OrbitCameraState& camera,
    const CameraConfig& camera_config,
    const ArenaGeometry3D& arena,
    const MovementConfig& movement_config,
    CombatEntityPool& enemies,
    ProjectilePool& projectiles,
    MovementModifier& out_movement_modifier) noexcept {
    // Always clear movement modifier at entry so failed calls never leave stale overrides.
    out_movement_modifier = MovementModifier{};

    // Validate input, camera/movement configs, camera angles, and arena/enemy pool counts.
    if ((validate_input_frame(input) != ErrorCode::Ok) ||
        (validate_camera_config(camera_config) != ErrorCode::Ok) ||
        (validate_movement_config(movement_config) != ErrorCode::Ok) ||
        (!std::isfinite(camera.yaw_radians)) || (!std::isfinite(camera.pitch_radians)) ||
        (!std::isfinite(camera.current_distance_meters)) ||
        (arena.block_count > ArenaGeometry3D::kMaxBlocks) ||
        (enemies.enemy_count > CombatEntityPool::kMaxEnemies)) {
        return ErrorCode::InvalidArgument;
    }

    // Step 1: Advance cooldowns, health flash/i-frame timers, and handle player defeat/respawn.
    tick_combat_timers(combat, input.dt_seconds);
    if (handle_player_defeat_and_respawn(
            combat,
            player,
            input.dt_seconds,
            arena,
            out_movement_modifier)) {
        return ErrorCode::Ok;
    }

    // Step 2: Allow DodgeDash (key 4) to launch from Idle or cleanly cancel Charging/Recovery.
    const bool started_dodge{try_start_dodge_dash(combat, input, camera, out_movement_modifier)};
    if (!started_dodge) {
        try_start_offensive_skill(combat, input, camera, out_movement_modifier);
    }

    // Step 3: Step the active combat phase exhaustively without hiding cases behind default.
    switch (combat.phase) {
        case CastPhase::Idle:
            break;
        case CastPhase::Charging:
            step_charging_phase(combat, input, camera, out_movement_modifier);
            break;
        case CastPhase::Active:
            step_active_phase(
                combat,
                player,
                input,
                camera,
                camera_config,
                arena,
                movement_config,
                enemies,
                projectiles,
                out_movement_modifier);
            break;
        case CastPhase::Recovery: {
            const SkillDefinition& def{get_skill_definition(combat.active_skill)};
            combat.phase_elapsed_seconds += input.dt_seconds;
            if (combat.phase_elapsed_seconds >= def.recovery_seconds) {
                combat.phase = CastPhase::Idle;
                combat.phase_elapsed_seconds = 0.0F;
            }
            break;
        }
    }

    return ErrorCode::Ok;
}

}  // namespace game_core
