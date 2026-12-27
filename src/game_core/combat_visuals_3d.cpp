#include "combat_visuals_3d.hpp"

#include <array>
#include <cmath>
#include <iterator>

namespace game_core {

namespace {

// 0.5F and 2.0F convert between half-extents/radii and full box/sphere scales cleanly.
constexpr float kHalfFactor{0.5F};
constexpr float kDoubleFactor{2.0F};

// Overhead bar geometry dimensions (meters) tuned for legibility from 3 m to 16 m orbit zoom.
constexpr float kOverheadBarWidthMeters{1.20F};
constexpr float kOverheadBarHeightMeters{0.12F};
constexpr float kOverheadBarDepthMeters{0.04F};
constexpr float kOverheadBarFillDepthBoostMeters{0.02F};
constexpr float kOverheadBarFillHeightRatio{0.85F};
constexpr float kHpBarHeightOffsetMeters{0.35F};
constexpr float kCastBarHeightOffsetMeters{0.55F};

// 0.65F places charging preview thrust corridors at player chest elevation matching hitbox origin.
constexpr float kChestHeightFraction{0.65F};
// 0.35 m half-height frames the 0.70 m tall 3D thrust corridor wireframe around chest height.
constexpr float kThrustWireframeHalfHeightMeters{0.35F};

// 0.04 m lifts ground AoE telegraph rings cleanly above floor and meter grid lines.
constexpr float kTelegraphRingLiftMeters{0.04F};
// 0.05 m minimum inner ring radius keeps expanding telegraph circle non-degenerate at t = 0.
constexpr float kMinInnerRingRadiusMeters{0.05F};

// 0.20 m places the crosshair strictly inside (near_z = 0.10 m, collision_margin = 0.25 m)
// so walls and the player proxy never occlude the center aiming reticle.
constexpr float kCrosshairDistanceMeters{0.20F};
constexpr float kCrosshairInnerGapMeters{0.0020F};
constexpr float kCrosshairOuterReachMeters{0.0065F};

// Player combat state palette (distinct per priority level for immediate visual readability).
constexpr ColorRgba kPlayerDeadColor{110U, 28U, 36U, 255U};
constexpr ColorRgba kHitFlashColor{255U, 255U, 255U, 255U};
constexpr ColorRgba kPlayerIframeColor{70U, 245U, 255U, 255U};
constexpr ColorRgba kPlayerCastingColor{255U, 152U, 56U, 255U};
constexpr ColorRgba kPlayerAirborneColor{92U, 200U, 245U, 255U};
constexpr ColorRgba kPlayerSprintColor{245U, 196U, 64U, 255U};
constexpr ColorRgba kPlayerGroundedColor{80U, 204U, 128U, 255U};

// Enemy, projectile, and 3D world-space bar colors.
constexpr ColorRgba kDummyColor{196U, 154U, 102U, 255U};
constexpr ColorRgba kStrikerColor{188U, 64U, 108U, 255U};
constexpr ColorRgba kPlayerBoltColor{255U, 224U, 88U, 255U};
constexpr ColorRgba kEnemyBoltColor{255U, 84U, 112U, 255U};
constexpr ColorRgba kBarBackdropColor{24U, 28U, 36U, 255U};
constexpr ColorRgba kPlayerHpFillColor{76U, 220U, 124U, 255U};
constexpr ColorRgba kEnemyHpFillColor{228U, 68U, 78U, 255U};
constexpr ColorRgba kCastBarChargingColor{245U, 168U, 52U, 255U};
constexpr ColorRgba kCastBarReadyColor{92U, 236U, 255U, 255U};

// Debug line colors for melee arcs, thrust corridors, enemy AoE telegraphs, and crosshair.
constexpr ColorRgba kSlashArcColor{255U, 238U, 128U, 255U};
constexpr ColorRgba kThrustActiveColor{255U, 178U, 64U, 255U};
constexpr ColorRgba kThrustPreviewChargingColor{224U, 152U, 68U, 255U};
constexpr ColorRgba kThrustPreviewReadyColor{92U, 236U, 255U, 255U};
constexpr ColorRgba kTelegraphOuterColor{235U, 52U, 64U, 255U};
constexpr ColorRgba kTelegraphInnerColor{255U, 156U, 48U, 255U};
constexpr ColorRgba kTelegraphAttackColor{255U, 232U, 72U, 255U};
constexpr ColorRgba kCrosshairColor{235U, 250U, 255U, 255U};

/**
 * @brief Descriptor for emitting a camera-facing 3D world-space progress bar.
 */
struct OverheadBarDesc {
    Vec3f center{0.0F, 0.0F, 0.0F};        ///< World-space center of the bar backdrop.
    float camera_yaw_radians{0.0F};        ///< Camera horizontal yaw aligning the bar facing.
    float fill_ratio{1.0F};                ///< Normalized fill fraction in [0.0F, 1.0F].
    ColorRgba fill_color{kPlayerHpFillColor}; ///< Foreground fill bar RGBA tint.
};

/**
 * @brief Descriptor for emitting an oriented horizontal 3D thrust corridor wireframe (12 lines).
 */
struct ThrustWireframeDesc {
    Vec3f origin{0.0F, 0.0F, 0.0F};          ///< Back-center world-space origin of corridor.
    float aim_yaw_radians{0.0F};             ///< Corridor forward yaw around +Y.
    float length_meters{3.2F};               ///< Corridor forward reach in meters.
    float half_width_meters{0.55F};          ///< Corridor half lateral width in meters.
    ColorRgba color{kThrustActiveColor};     ///< Unlit RGBA color of all 12 edges.
};

/**
 * @brief Descriptor for emitting a horizontal polygon ring on the XZ plane.
 */
struct GroundCircleDesc {
    Vec3f center{0.0F, 0.0F, 0.0F};          ///< Ring world-space center (including Y lift).
    float radius_meters{1.0F};               ///< Ring radius in meters (> 0).
    ColorRgba color{kTelegraphOuterColor};   ///< Unlit RGBA color of all ring segments.
};

/**
 * @brief Emits a camera-facing dark backing box plus proportional left-aligned fill box.
 *
 * @param desc Bar center, camera yaw orientation, fill ratio, and fill color.
 * @param out_scene Destination RenderScene3D buffer.
 * @return ErrorCode::Ok on success, or ErrorCode::BufferFull on mesh buffer overflow.
 */
[[nodiscard]] ErrorCode emit_overhead_bar(
    const OverheadBarDesc& desc,
    RenderScene3D& out_scene) noexcept {
    // Emit dark backdrop box oriented perpendicular to camera view direction.
    DrawMeshCommand bg{};
    bg.mesh_id = MeshId::Box;
    bg.transform.position = desc.center;
    bg.transform.yaw_radians = desc.camera_yaw_radians;
    bg.transform.scale = Vec3f{
        kOverheadBarWidthMeters,
        kOverheadBarHeightMeters,
        kOverheadBarDepthMeters};
    bg.color = kBarBackdropColor;
    const ErrorCode bg_status{out_scene.push_mesh(bg)};
    if (bg_status != ErrorCode::Ok) {
        return bg_status;
    }

    // Emit left-aligned proportional fill box slightly deeper than backdrop to avoid Z-fighting.
    const float clamped_ratio{clamp_float(desc.fill_ratio, 0.0F, 1.0F)};
    if (clamped_ratio <= 0.0F) {
        return ErrorCode::Ok;
    }

    const float fill_width{kOverheadBarWidthMeters * clamped_ratio};
    const float left_offset{-kHalfFactor * (kOverheadBarWidthMeters - fill_width)};
    const Vec3f cam_right{yaw_right_xz(desc.camera_yaw_radians)};
    DrawMeshCommand fill{};
    fill.mesh_id = MeshId::Box;
    fill.transform.position = vec3_add(desc.center, vec3_scale(cam_right, left_offset));
    fill.transform.yaw_radians = desc.camera_yaw_radians;
    fill.transform.scale = Vec3f{
        fill_width,
        kOverheadBarHeightMeters * kOverheadBarFillHeightRatio,
        kOverheadBarDepthMeters + kOverheadBarFillDepthBoostMeters};
    fill.color = desc.fill_color;
    return out_scene.push_mesh(fill);
}

/**
 * @brief Emits a 12-edge oriented horizontal 3D corridor wireframe matching ChargedThrust geometry.
 *
 * @param desc Corridor origin, aim yaw, reach length, half-width, and line color.
 * @param out_scene Destination RenderScene3D buffer.
 * @return ErrorCode::Ok on success, or ErrorCode::BufferFull on debug line overflow.
 */
[[nodiscard]] ErrorCode emit_thrust_corridor_wireframe(
    const ThrustWireframeDesc& desc,
    RenderScene3D& out_scene) noexcept {
    const Vec3f fwd{yaw_forward_xz(desc.aim_yaw_radians)};
    const Vec3f right{yaw_right_xz(desc.aim_yaw_radians)};
    const Vec3f half_r{vec3_scale(right, desc.half_width_meters)};
    const Vec3f full_f{vec3_scale(fwd, desc.length_meters)};
    const Vec3f up_off{0.0F, kThrustWireframeHalfHeightMeters, 0.0F};

    // Build the four bottom corners (back-left, back-right, front-right, front-left) and top ring.
    const Vec3f bl{vec3_sub(vec3_sub(desc.origin, half_r), up_off)};
    const Vec3f br{vec3_sub(vec3_add(desc.origin, half_r), up_off)};
    const Vec3f fr{vec3_add(br, full_f)};
    const Vec3f fl{vec3_add(bl, full_f)};
    const Vec3f full_up{0.0F, kThrustWireframeHalfHeightMeters * kDoubleFactor, 0.0F};
    const Vec3f tbl{vec3_add(bl, full_up)};
    const Vec3f tbr{vec3_add(br, full_up)};
    const Vec3f tfr{vec3_add(fr, full_up)};
    const Vec3f tfl{vec3_add(fl, full_up)};

    const std::array<DebugLineCommand, kThrustCorridorLineCount> edges{{
        DebugLineCommand{bl, br, desc.color},
        DebugLineCommand{br, fr, desc.color},
        DebugLineCommand{fr, fl, desc.color},
        DebugLineCommand{fl, bl, desc.color},
        DebugLineCommand{tbl, tbr, desc.color},
        DebugLineCommand{tbr, tfr, desc.color},
        DebugLineCommand{tfr, tfl, desc.color},
        DebugLineCommand{tfl, tbl, desc.color},
        DebugLineCommand{bl, tbl, desc.color},
        DebugLineCommand{br, tbr, desc.color},
        DebugLineCommand{fr, tfr, desc.color},
        DebugLineCommand{fl, tfl, desc.color}}};

    // Push all 12 wireframe segments sequentially.
    for (const DebugLineCommand& edge : edges) {
        const ErrorCode status{out_scene.push_line(edge)};
        if (status != ErrorCode::Ok) {
            return status;
        }
    }
    return ErrorCode::Ok;
}

/**
 * @brief Emits a QuickSlash horizontal fan sector (10 arc segments + 2 radial edges = 12 lines).
 *
 * @param visual Active QuickSlash geometry payload.
 * @param out_scene Destination RenderScene3D buffer.
 * @return ErrorCode::Ok on success, or ErrorCode::BufferFull on debug line overflow.
 */
[[nodiscard]] ErrorCode emit_slash_arc_lines(
    const ActiveSkillVisual& visual,
    RenderScene3D& out_scene) noexcept {
    const float start_yaw{visual.aim_yaw_radians - visual.half_angle_radians};
    const float step_yaw{
        (visual.half_angle_radians * kDoubleFactor) / static_cast<float>(kSlashArcSegmentCount)};

    Vec3f prev_pt{vec3_add(visual.origin, vec3_scale(yaw_forward_xz(start_yaw), visual.range_meters))};
    // Emit first radial edge from caster origin to the right-side arc boundary.
    const ErrorCode start_edge_status{
        out_scene.push_line(DebugLineCommand{visual.origin, prev_pt, kSlashArcColor})};
    if (start_edge_status != ErrorCode::Ok) {
        return start_edge_status;
    }

    // Emit the 10 outer arc segments sweeping across the full slash cone.
    for (std::size_t seg{1U}; seg <= kSlashArcSegmentCount; ++seg) {
        const float yaw{start_yaw + (static_cast<float>(seg) * step_yaw)};
        const Vec3f next_pt{
            vec3_add(visual.origin, vec3_scale(yaw_forward_xz(yaw), visual.range_meters))};
        const ErrorCode seg_status{
            out_scene.push_line(DebugLineCommand{prev_pt, next_pt, kSlashArcColor})};
        if (seg_status != ErrorCode::Ok) {
            return seg_status;
        }
        prev_pt = next_pt;
    }

    // Emit closing radial edge from caster origin to the left-side arc boundary.
    return out_scene.push_line(DebugLineCommand{visual.origin, prev_pt, kSlashArcColor});
}

/**
 * @brief Emits a 16-segment horizontal ground ring on the XZ plane.
 *
 * @param desc Ring center, radius, and RGBA color.
 * @param out_scene Destination RenderScene3D buffer.
 * @return ErrorCode::Ok on success, or ErrorCode::BufferFull on debug line overflow.
 */
[[nodiscard]] ErrorCode emit_ground_circle(
    const GroundCircleDesc& desc,
    RenderScene3D& out_scene) noexcept {
    const float angle_step{kTwoPi / static_cast<float>(kTelegraphRingSegmentCount)};
    Vec3f prev_pt{desc.center.x + desc.radius_meters, desc.center.y, desc.center.z};

    // Connect 16 evenly spaced ring vertices around the circle perimeter.
    for (std::size_t seg{1U}; seg <= kTelegraphRingSegmentCount; ++seg) {
        const float angle{static_cast<float>(seg) * angle_step};
        const Vec3f next_pt{
            desc.center.x + (desc.radius_meters * std::cos(angle)),
            desc.center.y,
            desc.center.z + (desc.radius_meters * std::sin(angle))};
        const ErrorCode status{out_scene.push_line(DebugLineCommand{prev_pt, next_pt, desc.color})};
        if (status != ErrorCode::Ok) {
            return status;
        }
        prev_pt = next_pt;
    }

    return ErrorCode::Ok;
}

/**
 * @brief Emits a 4-segment '+' crosshair reticle suspended 0.20 m ahead of the camera eye.
 *
 * @param camera_state Validated active frame CameraState3D.
 * @param out_scene Destination RenderScene3D buffer.
 * @return ErrorCode::Ok on success, or ErrorCode::BufferFull on debug line overflow.
 */
[[nodiscard]] ErrorCode emit_crosshair_reticle(
    const CameraState3D& camera_state,
    RenderScene3D& out_scene) noexcept {
    const Vec3f cam_fwd{normalize_vec3(vec3_sub(camera_state.target, camera_state.eye))};
    const Vec3f cam_right{normalize_vec3(vec3_cross(cam_fwd, camera_state.up))};
    const Vec3f cam_up{normalize_vec3(vec3_cross(cam_right, cam_fwd))};
    const Vec3f center{vec3_add(camera_state.eye, vec3_scale(cam_fwd, kCrosshairDistanceMeters))};

    const std::array<DebugLineCommand, kCrosshairLineCount> ticks{{
        DebugLineCommand{
            vec3_add(center, vec3_scale(cam_right, kCrosshairInnerGapMeters)),
            vec3_add(center, vec3_scale(cam_right, kCrosshairOuterReachMeters)),
            kCrosshairColor},
        DebugLineCommand{
            vec3_sub(center, vec3_scale(cam_right, kCrosshairInnerGapMeters)),
            vec3_sub(center, vec3_scale(cam_right, kCrosshairOuterReachMeters)),
            kCrosshairColor},
        DebugLineCommand{
            vec3_add(center, vec3_scale(cam_up, kCrosshairInnerGapMeters)),
            vec3_add(center, vec3_scale(cam_up, kCrosshairOuterReachMeters)),
            kCrosshairColor},
        DebugLineCommand{
            vec3_sub(center, vec3_scale(cam_up, kCrosshairInnerGapMeters)),
            vec3_sub(center, vec3_scale(cam_up, kCrosshairOuterReachMeters)),
            kCrosshairColor}}};

    // Push all 4 crosshair tick segments sequentially.
    for (const DebugLineCommand& tick : ticks) {
        const ErrorCode status{out_scene.push_line(tick)};
        if (status != ErrorCode::Ok) {
            return status;
        }
    }
    return ErrorCode::Ok;
}

/**
 * @brief Selects the tint color for a living enemy based on hit-flash and EnemyArchetype.
 *
 * @param enemy Active living EnemyEntity to shade.
 * @return Solid RGBA tint color.
 */
[[nodiscard]] ColorRgba select_enemy_color(const EnemyEntity& enemy) noexcept {
    // Flash bright white briefly whenever an attack connects.
    if (enemy.health.hit_flash_timer_seconds > 0.0F) {
        return kHitFlashColor;
    }

    // Dispatch exhaustively over EnemyArchetype without a default fallback.
    switch (enemy.archetype) {
        case EnemyArchetype::TrainingDummy:
            return kDummyColor;
        case EnemyArchetype::TelegraphStriker:
            return kStrikerColor;
    }
    return kDummyColor;
}

}  // namespace

/**
 * @brief Selects the visual tint color for the player CharacterProxy based on combat and movement state.
 *
 * @param player Read-only 3D player kinematic state.
 * @param combat Read-only 3D player combat state.
 * @return Solid RGBA tint color for rendering the player proxy.
 */
ColorRgba select_player_combat_color(
    const Player3DState& player,
    const PlayerCombatState& combat) noexcept {
    // Priority 1: Defeated player tints dark crimson while awaiting respawn.
    if (!combat.health.alive) {
        return kPlayerDeadColor;
    }
    // Priority 2: Incoming damage hit-flash overrides movement/cast tints briefly.
    if (combat.health.hit_flash_timer_seconds > 0.0F) {
        return kHitFlashColor;
    }
    // Priority 3: Active DodgeDash invulnerability frames glow electric cyan.
    if (combat.health.iframe_timer_seconds > 0.0F) {
        return kPlayerIframeColor;
    }
    // Priority 4: Active casting, charging, or attack swing glows warm orange.
    if ((combat.phase == CastPhase::Charging) || (combat.phase == CastPhase::Active)) {
        return kPlayerCastingColor;
    }
    // Priority 5-7: Preserve Milestone 2 airborne, sprint, and grounded movement tints.
    if (!player.grounded) {
        return kPlayerAirborneColor;
    }
    if (player.sprinting) {
        return kPlayerSprintColor;
    }
    return kPlayerGroundedColor;
}

/**
 * @brief Emits combat solid meshes (enemies, projectile spheres, overhead HP and cast/charge bars).
 *
 * @param player Read-only 3D player kinematic state.
 * @param combat Read-only player combat, HP, and cast/charge progress state.
 * @param enemies Read-only arena enemy pool.
 * @param projectiles Read-only active skill-shot projectile pool.
 * @param movement_config Read-only movement config supplying player height for overhead bar placement.
 * @param camera_yaw_radians Active camera yaw used to orient camera-facing overhead bars.
 * @param out_scene Destination RenderScene3D receiving emitted solid mesh commands.
 * @return ErrorCode::Ok on success, ErrorCode::InvalidArgument on corrupt counts/yaw, or
 *         ErrorCode::BufferFull if out_scene reaches mesh_capacity().
 */
ErrorCode emit_combat_meshes(
    const Player3DState& player,
    const PlayerCombatState& combat,
    const CombatEntityPool& enemies,
    const ProjectilePool& projectiles,
    const MovementConfig& movement_config,
    const float camera_yaw_radians,
    RenderScene3D& out_scene) noexcept {
    // Reject invalid enemy pool counts or non-finite camera yaw before emitting transforms.
    if ((enemies.enemy_count > CombatEntityPool::kMaxEnemies) ||
        (!std::isfinite(camera_yaw_radians))) {
        return ErrorCode::InvalidArgument;
    }

    // Step 1: Emit every active living enemy proxy and its camera-facing overhead HP bar.
    for (std::size_t i{0U}; i < enemies.enemy_count; ++i) {
        const auto enemy_it{std::next(enemies.enemies.cbegin(), static_cast<std::ptrdiff_t>(i))};
        if ((!enemy_it->active) || (!enemy_it->health.alive)) {
            continue;
        }

        DrawMeshCommand body{};
        body.mesh_id = MeshId::CharacterProxy;
        body.transform.position = Vec3f{
            enemy_it->position.x,
            enemy_it->position.y + (enemy_it->height * kHalfFactor),
            enemy_it->position.z};
        body.transform.yaw_radians = enemy_it->facing_yaw_radians;
        body.transform.scale = Vec3f{
            enemy_it->half_width * kDoubleFactor,
            enemy_it->height,
            enemy_it->half_width * kDoubleFactor};
        body.color = select_enemy_color(*enemy_it);
        const ErrorCode body_status{out_scene.push_mesh(body)};
        if (body_status != ErrorCode::Ok) {
            return body_status;
        }

        const float hp_ratio{
            (enemy_it->health.max_hp > 0.0F)
                ? (enemy_it->health.current_hp / enemy_it->health.max_hp)
                : 0.0F};
        const OverheadBarDesc enemy_bar{
            Vec3f{
                enemy_it->position.x,
                enemy_it->position.y + enemy_it->height + kHpBarHeightOffsetMeters,
                enemy_it->position.z},
            camera_yaw_radians,
            hp_ratio,
            kEnemyHpFillColor};
        const ErrorCode bar_status{emit_overhead_bar(enemy_bar, out_scene)};
        if (bar_status != ErrorCode::Ok) {
            return bar_status;
        }
    }

    // Step 2: Emit player overhead HP bar when damaged and cast/charge bar while Charging.
    if (combat.health.alive && (combat.health.current_hp < combat.health.max_hp)) {
        const float player_hp_ratio{
            (combat.health.max_hp > 0.0F) ? (combat.health.current_hp / combat.health.max_hp) : 0.0F};
        const OverheadBarDesc player_hp_bar{
            Vec3f{
                player.position.x,
                player.position.y + movement_config.player_height + kHpBarHeightOffsetMeters,
                player.position.z},
            camera_yaw_radians,
            player_hp_ratio,
            kPlayerHpFillColor};
        const ErrorCode hp_status{emit_overhead_bar(player_hp_bar, out_scene)};
        if (hp_status != ErrorCode::Ok) {
            return hp_status;
        }
    }

    if (combat.health.alive && (combat.phase == CastPhase::Charging)) {
        const SkillDefinition& active_def{get_skill_definition(combat.active_skill)};
        const bool charge_ready{
            active_def.hold_to_charge &&
            (combat.phase_elapsed_seconds >= active_def.min_charge_seconds)};
        const OverheadBarDesc cast_bar{
            Vec3f{
                player.position.x,
                player.position.y + movement_config.player_height + kCastBarHeightOffsetMeters,
                player.position.z},
            camera_yaw_radians,
            combat.charge_ratio,
            charge_ready ? kCastBarReadyColor : kCastBarChargingColor};
        const ErrorCode cast_status{emit_overhead_bar(cast_bar, out_scene)};
        if (cast_status != ErrorCode::Ok) {
            return cast_status;
        }
    }

    // Step 3: Emit every active projectile as a scaled MeshId::Sphere orb.
    for (const Projectile3D& proj : projectiles.projectiles) {
        if (!proj.active) {
            continue;
        }
        const float diameter{proj.radius_meters * kDoubleFactor};
        DrawMeshCommand orb{};
        orb.mesh_id = MeshId::Sphere;
        orb.transform.position = proj.position;
        orb.transform.scale = Vec3f{diameter, diameter, diameter};
        orb.color =
            (proj.owner_faction == EntityFaction::Player) ? kPlayerBoltColor : kEnemyBoltColor;
        const ErrorCode orb_status{out_scene.push_mesh(orb)};
        if (orb_status != ErrorCode::Ok) {
            return orb_status;
        }
    }

    return ErrorCode::Ok;
}

/**
 * @brief Emits 3D combat debug lines (slash arcs, thrust corridors, enemy AoE rings, crosshair).
 *
 * @param player Read-only 3D player kinematic state.
 * @param combat Read-only player combat and active melee visual state.
 * @param enemies Read-only arena enemy pool supplying TelegraphStriker AoE ring states.
 * @param camera_state Read-only active frame camera state used to suspend the near-plane crosshair.
 * @param crosshair_cam_active True when free mouse-look crosshair reticle should be emitted.
 * @param out_scene Destination RenderScene3D receiving emitted debug line segments.
 * @return ErrorCode::Ok on success, ErrorCode::InvalidArgument on invalid camera/counts, or
 *         ErrorCode::BufferFull if out_scene reaches line_capacity().
 */
ErrorCode emit_combat_debug_lines(
    const Player3DState& player,
    const PlayerCombatState& combat,
    const CombatEntityPool& enemies,
    const CameraState3D& camera_state,
    const bool crosshair_cam_active,
    RenderScene3D& out_scene) noexcept {
    // Validate enemy count and camera state before building debug geometry.
    if ((enemies.enemy_count > CombatEntityPool::kMaxEnemies) ||
        (validate_camera_state_3d(camera_state) != ErrorCode::Ok)) {
        return ErrorCode::InvalidArgument;
    }

    // Step 1: Emit active player melee arc or thrust corridor, or live ChargedThrust preview.
    if (combat.active_visual.active) {
        if (combat.active_visual.shape == SkillShape::MeleeArc) {
            const ErrorCode arc_status{emit_slash_arc_lines(combat.active_visual, out_scene)};
            if (arc_status != ErrorCode::Ok) {
                return arc_status;
            }
        } else if (combat.active_visual.shape == SkillShape::MeleeBox) {
            const ThrustWireframeDesc active_box{
                combat.active_visual.origin,
                combat.active_visual.aim_yaw_radians,
                combat.active_visual.range_meters,
                combat.active_visual.half_width_meters,
                kThrustActiveColor};
            const ErrorCode box_status{emit_thrust_corridor_wireframe(active_box, out_scene)};
            if (box_status != ErrorCode::Ok) {
                return box_status;
            }
        }
    } else if (
        combat.health.alive && (combat.phase == CastPhase::Charging) &&
        (combat.active_skill == SkillId::ChargedThrust)) {
        const SkillDefinition& def{get_skill_definition(SkillId::ChargedThrust)};
        const float ratio{clamp_float(combat.charge_ratio, 0.0F, 1.0F)};
        const float live_len{
            def.range_meters * (1.0F + ((def.max_charge_range_multiplier - 1.0F) * ratio))};
        const bool ready{combat.phase_elapsed_seconds >= def.min_charge_seconds};
        const MovementConfig default_move{};
        const Vec3f preview_origin{
            player.position.x,
            player.position.y + (default_move.player_height * kChestHeightFraction),
            player.position.z};
        const ThrustWireframeDesc preview_box{
            preview_origin,
            combat.locked_aim_yaw_radians,
            live_len,
            def.half_width_meters,
            ready ? kThrustPreviewReadyColor : kThrustPreviewChargingColor};
        const ErrorCode preview_status{emit_thrust_corridor_wireframe(preview_box, out_scene)};
        if (preview_status != ErrorCode::Ok) {
            return preview_status;
        }
    }

    // Step 2: Emit ground AoE warning and impact flash rings for TelegraphStriker enemies.
    for (std::size_t i{0U}; i < enemies.enemy_count; ++i) {
        const auto enemy_it{std::next(enemies.enemies.cbegin(), static_cast<std::ptrdiff_t>(i))};
        if ((!enemy_it->active) || (!enemy_it->health.alive) ||
            (enemy_it->archetype != EnemyArchetype::TelegraphStriker)) {
            continue;
        }

        const Vec3f ring_center{
            enemy_it->telegraph_center.x,
            enemy_it->telegraph_center.y + kTelegraphRingLiftMeters,
            enemy_it->telegraph_center.z};
        if (enemy_it->ai_state == EnemyAiState::Telegraph) {
            const ErrorCode outer_status{emit_ground_circle(
                GroundCircleDesc{ring_center, enemy_it->telegraph_radius, kTelegraphOuterColor},
                out_scene)};
            if (outer_status != ErrorCode::Ok) {
                return outer_status;
            }
            const float progress{
                (enemy_it->telegraph_duration_seconds > 0.0F)
                    ? clamp_float(
                          enemy_it->ai_timer_seconds / enemy_it->telegraph_duration_seconds,
                          0.0F,
                          1.0F)
                    : 1.0F};
            const float inner_radius{
                clamp_float(
                    enemy_it->telegraph_radius * progress,
                    kMinInnerRingRadiusMeters,
                    enemy_it->telegraph_radius)};
            const ErrorCode inner_status{emit_ground_circle(
                GroundCircleDesc{ring_center, inner_radius, kTelegraphInnerColor},
                out_scene)};
            if (inner_status != ErrorCode::Ok) {
                return inner_status;
            }
        } else if (enemy_it->ai_state == EnemyAiState::Attack) {
            const ErrorCode blast_status{emit_ground_circle(
                GroundCircleDesc{ring_center, enemy_it->telegraph_radius, kTelegraphAttackColor},
                out_scene)};
            if (blast_status != ErrorCode::Ok) {
                return blast_status;
            }
        }
    }

    // Step 3: Emit near-plane '+' crosshair reticle whenever crosshair mouse-look mode is active.
    if (crosshair_cam_active) {
        return emit_crosshair_reticle(camera_state, out_scene);
    }

    return ErrorCode::Ok;
}

}  // namespace game_core
