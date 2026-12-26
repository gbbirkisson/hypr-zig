const std = @import("std");
const util = @import("build_util");

const flags: []const []const u8 = &.{
    "-Wno-missing-field-initializers",
    "-Wno-unused-parameter",
    "-std=c++23",
};

// Sources without Wayland or UI, compiled into every test.
const testable = [_][]const u8{
    "src/PickerData.cpp",
    "src/preview/Pixels.cpp",
};

pub fn build(b: *std.Build) !void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});

    const test_step = b.step("test", "Run unit tests");
    for (try util.glob(b, b.path(""), .{ .include = &.{"test/*.cpp"} })) |t| {
        const mod = b.createModule(.{ .target = target, .optimize = optimize, .link_libcpp = true });
        mod.addIncludePath(b.path("src"));
        mod.linkLibrary(b.dependency("hyprgraphics", .{ .target = target, .optimize = optimize }).artifact("hyprgraphics"));
        mod.linkLibrary(b.dependency("hyprutils", .{ .target = target, .optimize = optimize }).artifact("hyprutils"));
        mod.addCSourceFiles(.{ .root = b.path(""), .files = &testable, .flags = flags });
        mod.addCSourceFiles(.{ .root = b.path(""), .files = &.{t}, .flags = flags });
        const exe = b.addExecutable(.{ .name = std.fs.path.stem(t), .root_module = mod });
        test_step.dependOn(&b.addRunArtifact(exe).step);
    }

    const opts = .{ .target = target, .optimize = optimize };
    const wayland = b.dependency("wayland", opts);
    const scanner = b.dependency("hyprwayland_scanner", .{}).artifact("hyprwayland-scanner");
    const hp = b.dependency("hyprland_protocols", .{}).namedLazyPath("root");
    // hyprtoolkit links aquamarine, which already compiles the wayland.xml classes.
    const provided = &(@import("aquamarine").protocols ++ @import("wayland").protocols);

    const gen = b.addWriteFiles();
    var protos: std.ArrayList([]const u8) = .empty;
    if (util.hyprwaylandProtocol(b, scanner, gen, hp.path(b, "protocols/hyprland-toplevel-export-v1.xml"), "hyprland-toplevel-export-v1", .{ .side = .client, .provided = provided })) |c| try protos.append(b.allocator, c);
    if (util.hyprwaylandProtocol(b, scanner, gen, wayland.namedLazyPath("wayland-xml"), "wayland", .{ .side = .client, .flags = &.{"--wayland-enums"}, .provided = provided })) |c| try protos.append(b.allocator, c);

    const mod = b.createModule(.{ .target = target, .optimize = optimize, .link_libcpp = true, .strip = optimize != .debug });
    mod.addIncludePath(b.path("src"));
    mod.addIncludePath(gen.getDirectory().path(b, "protocols"));
    for ([_][2][]const u8{
        .{ "hyprgraphics", "hyprgraphics" },
        .{ "hyprtoolkit", "hyprtoolkit" },
        .{ "hyprutils", "hyprutils" },
        .{ "libxkbcommon", "xkbcommon" },
    }) |d| mod.linkLibrary(b.dependency(d[0], opts).artifact(d[1]));
    mod.linkLibrary(wayland.artifact("wayland-client"));
    mod.addCSourceFiles(.{ .root = b.path(""), .files = try util.glob(b, b.path(""), .{ .include = &.{"src/**/*.cpp"} }), .flags = flags });
    mod.addCSourceFiles(.{ .root = gen.getDirectory(), .files = protos.items, .flags = flags });
    const exe = b.addExecutable(.{ .name = "share-picker", .root_module = mod });
    exe.rdynamic = true;
    b.installArtifact(exe);
    b.addNamedLazyPath("data", b.addWriteFiles().getDirectory());
}
