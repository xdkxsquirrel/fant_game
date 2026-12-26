#include "simulation_3d.hpp"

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

// Emerald green (80, 204, 128, 255) denotes standard grounded idle/running player state.
constexpr ColorRgba kPlayerGroundedColor{80U, 204U, 128U, 255U};

// Golden amber (245, 196, 64, 255) highlights active Shift sprinting state.
constexpr ColorRgba kPlayerSprintColor{245U, 196U, 64U, 255U};

// Bright sky cyan (92, 200, 245, 255) distinguishes airborne jump/falling state visually.
constexpr ColorRgba kPlayerAirborneColor{92U, 200U, 245U, 255U};

// Soft steel-blue (150, 168, 196, 255) outlines the 60 m x 60 m arena perimeter clearly.
constexpr ColorRgba kPerimeterLineColor{150U, 168U, 196U, 255U};

// Bright yellow (255, 232, 72, 255) highlights the player's forward facing direction ray.
constexpr ColorRgba kFacingRayColor{255U, 232U, 72U, 255U};

/**
 * @brief Selects the visual tint color for the player proxy based on airborne and sprint state.
 *
 * @param player Read-only 3D player state.
 * @return Cyan when airborne, amber when sprinting on ground, or emerald when grounded/running.
 */
[[nodiscard]] ColorRgba select_player_color(const Player3DState& player) noexcept {
    // Highlight airborne state first so mid-air jump arcs read distinctly even if Shift is held.
    if (!player.grounded) {
        return kPlayerAirborneColor;
    }

    // Highlight Shift sprinting while grounded with golden amber.
    if (player.sprinting) {
        return kPlayerSprintColor;
    }

    return kPlayerGroundedColor;
}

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
    player_cmd.color = select_player_color(world.player);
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

}  // namespace

/**
 * @brief Validates tuning configs, builds the default 3D graybox arena, and spawns the player.
 *
 * @param world WorldState3D instance initialized in place.
 * @return ErrorCode::Ok if movement_config and camera_config are valid;
 *         ErrorCode::InvalidArgument otherwise.
 */
ErrorCode init_world_3d(WorldState3D& world) noexcept {
    // Reject invalid movement or camera tuning configs before mutating world state.
    if ((validate_movement_config(world.movement_config) != ErrorCode::Ok) ||
        (validate_camera_config(world.camera_config) != ErrorCode::Ok)) {
        return ErrorCode::InvalidArgument;
    }

    // Build default 60 m x 60 m graybox arena and spawn player grounded at origin facing -Z.
    world.arena = build_default_graybox_arena();
    world.player = Player3DState{};
    world.player.position = Vec3f{0.0F, world.arena.ground_y, 0.0F};
    world.player.facing_yaw_radians = 0.0F;
    world.player.grounded = true;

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
 * @brief Advances the 3D sandbox simulation by one validated tick and emits a RenderScene3D.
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

    // Step 1: Integrate 3D camera-relative movement, sprint, jump physics, and AABB collisions.
    const ErrorCode move_status{step_player_movement_3d(
        world.player,
        input,
        world.camera.yaw_radians,
        world.arena,
        world.movement_config)};
    if (move_status != ErrorCode::Ok) {
        return move_status;
    }

    // Step 2: Step Classic Hybrid MMO orbit camera and spring-arm occlusion around updated feet.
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

    // Step 3: Commit tick increment and populate RenderScene3D camera, lighting, meshes, and lines.
    ++world.tick_count;
    out_scene.set_camera(camera_state);
    out_scene.set_light(DirectionalLight3D{});

    const ErrorCode mesh_status{emit_arena_and_player_meshes(world, out_scene)};
    if (mesh_status != ErrorCode::Ok) {
        return mesh_status;
    }

    return emit_debug_lines(world, out_scene);
}

}  // namespace game_core
