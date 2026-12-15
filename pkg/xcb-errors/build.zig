const std = @import("std");
const util = @import("build_util");

// extensions.py imports xml.etree.cElementTree, removed in Python 3.9.
const gen_script =
    \\import sys, xml.etree.ElementTree
    \\sys.modules["xml.etree.cElementTree"] = xml.etree.ElementTree
    \\sys.argv = sys.argv[1:]
    \\exec(open(sys.argv[0]).read())
;

pub fn build(b: *std.Build) !void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});
    const upstream = b.dependency("upstream", .{});
    const xcb_proto = b.dependency("xcb_proto", .{});

    const gen = b.addSystemCommand(&.{ "python3", "-c", gen_script });
    gen.addFileArg(upstream.path("src/extensions.py"));
    const extensions = gen.addOutputFileArg("extensions.c");
    for (try util.glob(b, xcb_proto.path(""), .{ .include = &.{"src/*.xml"} })) |xml| gen.addFileArg(xcb_proto.path(xml));

    const mod = b.createModule(.{ .target = target, .optimize = optimize, .link_libc = true });
    mod.addIncludePath(upstream.path("src"));
    mod.linkSystemLibrary("xcb", .{});
    mod.addCSourceFile(.{ .file = upstream.path("src/xcb_errors.c") });
    mod.addCSourceFile(.{ .file = extensions });

    const lib = b.addLibrary(.{ .name = "xcb-errors", .root_module = mod, .linkage = .static });
    lib.installHeader(upstream.path("src/xcb_errors.h"), "xcb/xcb_errors.h");
    b.installArtifact(lib);
}
