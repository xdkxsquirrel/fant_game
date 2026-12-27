#include "simulation_3d.hpp"

#include "combat_visuals_3d.hpp"

#include <cstddef>
#include <iterator>

namespace game_core {

namespace {

// 0.5F computes exact box/character geometric midpoints without double promotion.
constexpr float kHalfFactor{0.5F};

// 2.0F converts half-extents / half-width into full world-space mesh scale extents.
constexpr float kDoubleFactor{2.0F};

// 0.02 m lifts arena perimeter debug lines slightly above ground_y to prevent Z-fighting.
constexpr float kPerimeterLineLiftMeters{0.02F};

// 0.65F places the forward-facing debug indicator ray at upper chest height on the character.
constexpr float kChestHeightFraction{0.65F};

// 1.5 m length makes the character forward-facing debug vector clearly readable from orbit zoom.
constexpr float kFacingRayLengthMeters{1.5F};

// Muted cool slate (62, 72, 86, 255) grounds the arena floor without competing with obstacles.
constexpr ColorRgba kGroundColor{62U, 72U, 86U, 255U};

// Soft steel-blue (150, 168, 196, 255) outlines the 60 m x 60 m arena perimeter clearly.
constexpr ColorRgba kPerimeterLineColor{150U, 168U, 196U, 255U};

// Bright yellow (255, 232, 72, 255) highlights the player's forward facing direction ray.
constexpr ColorRgba kFacingRayColor{255U, 232U, 72U, 255U};

/**
 * @brief Emits ground plane, static arena blocks, and player character proxy into out_scene.
 *
 * @param world Read-only 3D simulation state to visualize.
 * @param out_scene Destination RenderScene3D buffer.
 * @return ErrorCode::Ok if all mesh commands succeeded; otherwise the first ErrorCode encountered.
 */
[[nodiscard]] ErrorCode emit_arena_and_player_meshes(
    const WorldState3D& world,
    RenderScene3D& out_scene) noexcept {
    // Emit step 1: floor ground quad scaled to cover [-half_extent, +half_extent] on X and Z.
    DrawMeshCommand ground_cmd{};
    ground_cmd.mesh_id = MeshId::GroundGrid;
    ground_cmd.transform.position = Vec3f{0.0F, world.arena.ground_y, 0.0F};
    ground_cmd.transform.scale = Vec3f{
        world.arena.half_extent_x * kDoubleFactor,
        1.0F,
        world.arena.half_extent_z * kDoubleFactor};
    ground_cmd.color = kGroundColor;
    const ErrorCode ground_status{out_scene.push_mesh(ground_cmd)};
    if (ground_status != ErrorCode::Ok) {
        return ground_status;
    }

    // Emit step 2: one scaled unit Box per active static graybox obstacle in arena.blocks.
    for (std::size_t i{0U}; i < world.arena.block_count; ++i) {
        const auto block_it{std::next(world.arena.blocks.cbegin(), static_cast<std::ptrdiff_t>(i))};
        const Aabb3D& bounds{block_it->bounds};
        DrawMeshCommand block_cmd{};
        block_cmd.mesh_id = MeshId::Box;
        block_cmd.transform.position = Vec3f{
            (bounds.min.x + bounds.max.x) * kHalfFactor,
            (bounds.min.y + bounds.max.y) * kHalfFactor,
            (bounds.min.z + bounds.max.z) * kHalfFactor};
        block_cmd.transform.scale = vec3_sub(bounds.max, bounds.min);
        block_cmd.color = block_it->color;
        const ErrorCode block_status{out_scene.push_mesh(block_cmd)};
        if (block_status != ErrorCode::Ok) {
            return block_status;
        }
    }

    // Emit step 3: upright CharacterProxy centered on player torso with state-dependent tint.
    DrawMeshCommand player_cmd{};
    player_cmd.mesh_id = MeshId::CharacterProxy;
    player_cmd.transform.position = Vec3f{
        world.player.position.x,
        world.player.position.y + (world.movement_config.player_height * kHalfFactor),
        world.player.position.z};
    player_cmd.transform.yaw_radians = world.player.facing_yaw_radians;
    player_cmd.transform.scale = Vec3f{
        world.movement_config.player_half_width * kDoubleFactor,
        world.movement_config.player_height,
        world.movement_config.player_half_width * kDoubleFactor};
    player_cmd.color = select_player_combat_color(world.player, world.player_combat);
    return out_scene.push_mesh(player_cmd);
}

/**
 * @brief Emits arena perimeter outline and player forward-facing debug lines into out_scene.
 *
 * @param world Read-only 3D simulation state to visualize.
 * @param out_scene Destination RenderScene3D buffer.
 * @return ErrorCode::Ok if all debug line commands succeeded; otherwise the first push ErrorCode.
 */
[[nodiscard]] ErrorCode emit_debug_lines(
    const WorldState3D& world,
    RenderScene3D& out_scene) noexcept {
    // Build the four corners of the playable arena perimeter slightly above ground_y.
    const float line_y{world.arena.ground_y + kPerimeterLineLiftMeters};
    const float hx{world.arena.half_extent_x};
    const float hz{world.arena.half_extent_z};
    const Vec3f nw{-hx, line_y, -hz};
    const Vec3f ne{hx, line_y, -hz};
    const Vec3f se{hx, line_y, hz};
    const Vec3f sw{-hx, line_y, hz};

    // Build a 1.5 m forward-facing debug vector extending from the player's chest along facing yaw.
    const Vec3f chest{
        world.player.position.x,
        world.player.position.y + (world.movement_config.player_height * kChestHeightFraction),
        world.player.position.z};
    const Vec3f facing_dir{yaw_forward_xz(world.player.facing_yaw_radians)};
    const Vec3f facing_tip{vec3_add(chest, vec3_scale(facing_dir, kFacingRayLengthMeters))};

    // Push all 4 perimeter segments plus the player facing ray sequentially.
    const std::array<DebugLineCommand, 5U> lines{{
        DebugLineCommand{nw, ne, kPerimeterLineColor},
        DebugLineCommand{ne, se, kPerimeterLineColor},
        DebugLineCommand{se, sw, kPerimeterLineColor},
        DebugLineCommand{sw, nw, kPerimeterLineColor},
        DebugLineCommand{chest, facing_tip, kFacingRayColor}}};

    for (const DebugLineCommand& line : lines) {
        const ErrorCode status{out_scene.push_line(line)};
        if (status != ErrorCode::Ok) {
            return status;
        }
    }

    return ErrorCode::Ok;
}

/**
 * @brief Emits the complete frame RenderScene3D (camera, light, arena, combat meshes, and lines).
 *
 * @param world Read-only 3D simulation state to visualize.
 * @param camera_state Resolved frame CameraState3D.
 * @param crosshair_cam_active True when near-plane crosshair reticle should be emitted.
 * @param out_scene Destination RenderScene3D buffer.
 * @return ErrorCode::Ok on success, or the first ErrorCode returned by any emitter.
 */
[[nodiscard]] ErrorCode emit_world_scene_3d(
    const WorldState3D& world,
    const CameraState3D& camera_state,
    const bool crosshair_cam_active,
    RenderScene3D& out_scene) noexcept {
    out_scene.set_camera(camera_state);
    out_scene.set_light(DirectionalLight3D{});

    // Emit arena floor, static obstacles, and player proxy, followed by combat meshes.
    const ErrorCode arena_status{emit_arena_and_player_meshes(world, out_scene)};
    if (arena_status != ErrorCode::Ok) {
        return arena_status;
    }
    const ErrorCode combat_mesh_status{emit_combat_meshes(
        world.player,
        world.player_combat,
        world.enemies,
        world.projectiles,
        world.movement_config,
        world.camera.yaw_radians,
        out_scene)};
    if (combat_mesh_status != ErrorCode::Ok) {
        return combat_mesh_status;
    }

    // Emit arena perimeter + facing ray, followed by combat arcs, telegraphs, and crosshair.
    const ErrorCode base_lines_status{emit_debug_lines(world, out_scene)};
    if (base_lines_status != ErrorCode::Ok) {
        return base_lines_status;
    }
    return emit_combat_debug_lines(
        world.player,
        world.player_combat,
        world.enemies,
        camera_state,
        crosshair_cam_active,
        out_scene);
}

}  // namespace

/**
 * @brief Validates tuning configs, builds the default 3D graybox arena and enemies, and spawns player.
 *
 * @param world WorldState3D instance initialized in place.
 * @return ErrorCode::Ok if movement_config, camera_config, and enemy_ai_config are valid;
 *         ErrorCode::InvalidArgument otherwise.
 */
ErrorCode init_world_3d(WorldState3D& world) noexcept {
    // Reject invalid movement, camera, or enemy AI tuning configs before mutating world state.
    if ((validate_movement_config(world.movement_config) != ErrorCode::Ok) ||
        (validate_camera_config(world.camera_config) != ErrorCode::Ok) ||
        (validate_enemy_ai_config(world.enemy_ai_config) != ErrorCode::Ok)) {
        return ErrorCode::InvalidArgument;
    }

    // Build default 60 m x 60 m graybox arena, default enemies, and clear combat state.
    world.arena = build_default_graybox_arena();
    world.player = Player3DState{};
    world.player.position = Vec3f{0.0F, world.arena.ground_y, 0.0F};
    world.player.facing_yaw_radians = 0.0F;
    world.player.grounded = true;
    world.player_combat = PlayerCombatState{};
    world.enemies = build_default_combat_enemies();
    world.projectiles = ProjectilePool{};

    // Initialize orbit camera behind player at default zoom distance and gentle downward pitch.
    world.camera = OrbitCameraState{};
    world.camera.target_distance_meters = world.camera_config.default_distance_meters;
    world.camera.current_distance_meters = world.camera_config.default_distance_meters;
    world.camera.pitch_radians = clamp_float(
        world.camera.pitch_radians,
        world.camera_config.min_pitch_radians,
        world.camera_config.max_pitch_radians);

    world.tick_count = 0ULL;
    world.initialized = true;
    return ErrorCode::Ok;
}

/**
 * @brief Advances the 3D combat sandbox simulation by one validated tick and emits a RenderScene3D.
 *
 * @param world Mutable 3D simulation state advanced by one fixed timestep.
 * @param input Validated platform-agnostic input snapshot for this tick.
 * @param out_scene Caller-owned 3D render scene populated with frame commands.
 * @return ErrorCode::Ok on success, ErrorCode::InvalidArgument on invalid world/input/state, or
 *         ErrorCode::BufferFull if out_scene cannot store all emitted meshes or debug lines.
 */
ErrorCode tick_3d(
    WorldState3D& world,
    const InputFrame& input,
    RenderScene3D& out_scene) noexcept {
    // Always clear caller render scene immediately so error paths never leave stale commands.
    out_scene.clear();

    // Reject simulation steps on an uninitialized world or invalid input frame.
    if ((!world.initialized) || (validate_input_frame(input) != ErrorCode::Ok)) {
        return ErrorCode::InvalidArgument;
    }

    // Step 1: Step player skill-shot combat to compute movement overrides and resolve melee/bolts.
    MovementModifier movement_modifier{};
    const ErrorCode combat_status{step_player_combat(
        world.player_combat,
        world.player,
        input,
        world.camera,
        world.camera_config,
        world.arena,
        world.movement_config,
        world.enemies,
        world.projectiles,
        movement_modifier)};
    if (combat_status != ErrorCode::Ok) {
        return combat_status;
    }

    // Step 2: Integrate 3D movement, moving-cast speed scaling, dodge dash, and AABB collisions.
    const ErrorCode move_status{step_player_movement_3d(
        world.player,
        input,
        world.camera.yaw_radians,
        world.arena,
        world.movement_config,
        movement_modifier)};
    if (move_status != ErrorCode::Ok) {
        return move_status;
    }

    // Step 3: Step linear skill-shot projectiles and enemy AI against updated player bounds.
    const Aabb3D player_aabb{compute_player_aabb(world.player.position, world.movement_config)};
    const ErrorCode proj_status{step_projectiles(
        world.projectiles,
        input.dt_seconds,
        world.arena,
        world.enemies,
        player_aabb,
        world.player_combat.health)};
    if (proj_status != ErrorCode::Ok) {
        return proj_status;
    }
    const ErrorCode ai_status{step_enemies_ai(
        world.enemies,
        input.dt_seconds,
        world.player.position,
        player_aabb,
        world.player_combat.health,
        world.arena,
        world.enemy_ai_config)};
    if (ai_status != ErrorCode::Ok) {
        return ai_status;
    }

    // Step 4: Step Hybrid MMO / Crosshair orbit camera and spring-arm occlusion around updated feet.
    CameraState3D camera_state{};
    const ErrorCode cam_status{update_orbit_camera_3d(
        world.camera,
        input,
        world.player.position,
        world.arena,
        world.camera_config,
        camera_state)};
    if (cam_status != ErrorCode::Ok) {
        return cam_status;
    }

    // Step 5: Commit tick increment and emit complete 3D RenderScene3D output.
    ++world.tick_count;
    return emit_world_scene_3d(world, camera_state, input.crosshair_cam_active, out_scene);
}

}  // namespace game_core
