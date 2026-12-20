import os
from pathlib import Path
from typing import TYPE_CHECKING

from SCons.Util import WhereIs

from methods import print_error, print_info, print_warning

if TYPE_CHECKING:
    from SCons.Script.SConscript import SConsEnvironment


def get_name():
    return "Nintendo Wii"


def _find_devkitpro():
    for candidate in [
        os.environ.get("DEVKITPRO", ""),
        r"D:\devkitPro",
        r"C:\devkitPro",
        "/opt/devkitpro",
    ]:
        if candidate and os.path.isdir(candidate):
            return candidate
    return "/opt/devkitpro"


def can_build():
    devkitpro = _find_devkitpro()
    devkitppc = os.environ.get("DEVKITPPC", os.path.join(devkitpro, "devkitPPC"))
    if not os.path.isdir(devkitppc):
        devkitppc = os.path.join(devkitpro, "devkitPPC")
    gxx = Path(devkitppc) / "bin" / "powerpc-eabi-g++"
    if gxx.exists() or gxx.with_suffix(".exe").exists():
        return True
    return WhereIs("powerpc-eabi-g++") is not None


def get_tools(env: "SConsEnvironment"):
    return ["cc", "c++", "ar", "link"]


def get_opts():
    from SCons.Variables import BoolVariable, EnumVariable

    return [
        ("devkitpro_path", "Path to devkitPro installation", os.environ.get("DEVKITPRO", "/opt/devkitpro")),
        EnumVariable(
            "wii_video_mode",
            "Default Wii video mode (auto, ntsc_480i, ntsc_480p, pal_576i, pal_480p)",
            "auto",
            ["auto", "ntsc_480i", "ntsc_480p", "pal_576i", "pal_480p"],
            ignorecase=2,
        ),
        EnumVariable(
            "wii_quality_preset",
            "Wii GX visual quality preset (performance, balanced, retro)",
            "balanced",
            ["performance", "balanced", "retro"],
            ignorecase=2,
        ),
        BoolVariable("wii_enable_3d", "Enable Wii GX 3D rendering pipeline", True),
        BoolVariable("wii_enable_2d", "Enable Wii GX 2D rendering pipeline", True),
        BoolVariable("wii_motionplus", "Enable Wii MotionPlus gyroscope support", True),
        BoolVariable("wii_dol_output", "Convert final ELF binary to Homebrew .dol via elf2dol", True),
    ]


def get_doc_classes():
    return [
        "EditorExportPlatformWii",
        "WiiMote",
    ]


def get_doc_path():
    return "doc_classes"


def get_flags():
    return {
        "arch": "ppc32",
        "target": "template_release",
        "vulkan": False,
        "d3d12": False,
        "metal": False,
        "opengl3": False,
        "rendering_device": False,
        "use_volk": False,
        "openxr": False,
        "threads": False,
        "builtin_pcre2_with_jit": False,
        "disable_3d": False,
        "disable_advanced_gui": True,
        "module_astcenc_enabled": False,
        "module_fbx_enabled": False,
        "module_jolt_physics_enabled": False,
        "module_jsonrpc_enabled": False,
        "module_mbedtls_enabled": False,
        "module_mobile_vr_enabled": False,
        "module_freetype_enabled": True,
        "module_text_server_fb_enabled": True,
        "module_navigation_2d_enabled": False,
        "module_navigation_3d_enabled": False,
        "module_text_server_adv_enabled": False,
        "module_tinyexr_enabled": False,
        "module_upnp_enabled": False,
        "module_vhacd_enabled": False,
        "module_visual_shader_enabled": False,
        "module_webrtc_enabled": False,
        "module_websocket_enabled": False,
        "module_basis_universal_enabled": False,
        "module_betsy_enabled": False,
        "module_camera_enabled": False,
        "module_cvtt_enabled": False,
        "module_dds_enabled": False,
        "module_etcpak_enabled": False,
        "module_glslang_enabled": False,
        "module_interactive_music_enabled": False,
        "module_ktx_enabled": False,
        "module_lightmapper_rd_enabled": False,
        "module_meshoptimizer_enabled": False,
        "module_msdfgen_enabled": False,
        "module_objectdb_profiler_enabled": False,
        "module_openxr_enabled": False,
        "module_raycast_enabled": False,
        "module_texture_streaming_enabled": False,
        "module_theora_enabled": False,
        "module_webxr_enabled": False,
        "module_xatlas_unwrap_enabled": False,
        "accesskit": False,
        "graphite": False,
        "optimize": "size_extra",
    }


def configure(env: "SConsEnvironment"):
    devkitpro = env["devkitpro_path"]
    if not os.path.isdir(devkitpro):
        devkitpro = _find_devkitpro()
    devkitppc = os.environ.get("DEVKITPPC", "")
    if not devkitppc or not os.path.isdir(devkitppc):
        devkitppc = os.path.join(devkitpro, "devkitPPC")
    libogc = os.path.join(devkitpro, "libogc")
    portlibs = os.path.join(devkitpro, "portlibs", "wii")

    bin_dir = os.path.join(devkitppc, "bin")
    tools_dir = os.path.join(devkitpro, "tools", "bin")
    if os.path.isdir(bin_dir):
        env.PrependENVPath("PATH", bin_dir)
    if os.path.isdir(tools_dir):
        env.PrependENVPath("PATH", tools_dir)

    env["CC"] = "powerpc-eabi-gcc"
    env["CXX"] = "powerpc-eabi-g++"
    env["AR"] = "powerpc-eabi-ar"
    env["RANLIB"] = "powerpc-eabi-ranlib"
    env["AS"] = "powerpc-eabi-as"
    env["LINK"] = "powerpc-eabi-g++"
    env["PROGSUFFIX"] = ".elf"
    env["TEMPFILEARGESCFUNC"] = lambda s: str(s).replace("\\", "/")
    env["ARCOM"] = "${TEMPFILE('$AR $ARFLAGS $TARGET $SOURCES', '$ARCOMSTR')}"
    env["LINKCOM"] = "${TEMPFILE('$LINK -o $TARGET $LINKFLAGS $__RPATH $SOURCES $_LIBDIRFLAGS $_LIBFLAGS', '$LINKCOMSTR')}"

    # Nintendo Wii Broadway PowerPC 750CL flags (aggressive size optimization to fit under 20MB DOL & in 24MB MEM1)
    arch_flags = [
        "-Oz",
        "-mrvl",
        "-mcpu=750",
        "-meabi",
        "-mhard-float",
        "-ffunction-sections",
        "-fdata-sections",
        "-fmerge-all-constants",
        "-ffp-contract=fast",
        "-fno-ident",
        "-fno-math-errno",
        "-fno-trapping-math",
        "-fno-stack-protector",
        "-fno-unwind-tables",
        "-fno-asynchronous-unwind-tables",
        "-fno-strict-aliasing",
    ]

    env.Append(CCFLAGS=arch_flags)
    env.Append(CXXFLAGS=["-fno-exceptions"])
    env.Append(
        LINKFLAGS=[
            "-mrvl",
            "-mcpu=750",
            "-meabi",
            "-mhard-float",
            "-Wl,--gc-sections",
            "-Wl,-O1",
            "-Wl,--wrap=__libogc_panic",
            "-Wl,--wrap=_stat_r",
            "-Wl,-Map=bin/godot_wii.map",
        ]
    )

    if env["lto"] != "none":
        env["AR"] = "powerpc-eabi-gcc-ar"
        env["RANLIB"] = "powerpc-eabi-gcc-ranlib"
        env.Append(CCFLAGS=["-flto=auto"])
        env.Append(LINKFLAGS=["-flto=auto", "-Oz"])

    # Platform defines
    env.Append(
        CPPDEFINES=[
            "WII_ENABLED",
            "GEKKO",
            "HW_RVL",
            "NO_THREADS",
            ("thread_local", ""),
            ("WII_VIDEO_MODE", f'\\"{env["wii_video_mode"]}\\"'),
            ("WII_QUALITY_PRESET", f'\\"{env["wii_quality_preset"]}\\"'),
        ]
    )

    if env["wii_enable_3d"]:
        env.Append(CPPDEFINES=["WII_3D_ENABLED"])
    if env["wii_enable_2d"]:
        env.Append(CPPDEFINES=["WII_2D_ENABLED"])
    if env["wii_motionplus"]:
        env.Append(CPPDEFINES=["WII_MOTIONPLUS_ENABLED"])

    # Include & library paths for libogc and portlibs
    env.Append(
        CPPPATH=[
            "#platform/wii",
            os.path.join(libogc, "include"),
            os.path.join(portlibs, "include"),
        ]
    )
    env.Append(
        LIBPATH=[
            os.path.join(libogc, "lib", "wii"),
            os.path.join(portlibs, "lib"),
        ]
    )

    # Core Wii homebrew libraries: wiiuse (Wiimote), bte (Bluetooth), fat (SD/USB), asnd (Audio), ogc (GX/VI/OS)
    env.Append(LIBS=["wiiuse", "bte", "fat", "asnd", "ogc", "m"])

    print_info(
        f"Configured Nintendo Wii build (devkitPPC: {devkitppc}, "
        f"3D={env['wii_enable_3d']}, 2D={env['wii_enable_2d']}, quality={env['wii_quality_preset']})"
    )
