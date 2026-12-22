#!/usr/bin/env python3
"""Descent 2 (ChocolateDescent 2, github.com/InsanityBringer/ChocolateDescent @ chocolate/UPSTREAM_COMMIT)
on the PAPP SDK. Data: /sd/roms/descent2 = the Descent 2 Interactive Demo (d2demo.hog/.pig/.ham)
or Descent 2 PC 1.2. Music: the .hmq songs with the game's FM banks on apps/descent's FM synth.

Only main_d2 + mve live here (chocolate/); the engine code both games share (2d, 3d, cfile,
platform, texmap ...) and the P4 glue (p4_*.cpp) are apps/descent's, built with -DBUILD_DESCENT2.
    python apps/descent2/build.py"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "papp-sdk", "tools"))
import papp_build  # noqa: E402

D1 = os.path.join(ROOT, "apps", "descent")
SHARED_CD = os.path.join(D1, "chocolate")
CD = os.path.join(HERE, "chocolate")

SHARED = ['2d/bitblt.cpp', '2d/bitmap.cpp', '2d/box.cpp', '2d/canvas.cpp', '2d/circle.cpp', '2d/disc.cpp',
          '2d/gpixel.cpp', '2d/gr.cpp', '2d/ibitblt.cpp', '2d/lbitblt.cpp', '2d/line.cpp', '2d/palette.cpp',
          '2d/pcx.cpp', '2d/pixel.cpp', '2d/poly.cpp', '2d/rect.cpp', '2d/rle.cpp', '2d/roller.cpp',
          '2d/scanline2d.cpp', '3d/clipper.cpp', '3d/draw.cpp', '3d/globvars.cpp', '3d/horizon.cpp',
          '3d/instance.cpp', '3d/interp.cpp', '3d/matrix.cpp', '3d/points.cpp', '3d/rod.cpp', '3d/setup.cpp',
          'cfile/cfile.cpp', 'fix/fix.cpp', 'fix/tables.cpp', 'iff/iff.cpp', 'main_shared/effects.cpp',
          'main_shared/songs.cpp', 'main_shared/texmerge.cpp', 'main_shared/text.cpp', 'mem/mem.cpp',
          'misc/args.cpp', 'misc/byteswap.cpp', 'misc/error.cpp', 'misc/hash.cpp', 'misc/parsarg.cpp',
          'misc/rand.cpp', 'platform/joy.cpp', 'platform/key.cpp', 'platform/mono.cpp', 'platform/mouse.cpp',
          'platform/platform_config.cpp', 'platform/platform_filesys.cpp', 'platform/s_midi.cpp',
          'platform/s_sequencer.cpp', 'platform/fileutil.cpp', 'platform/strutil.cpp', 'vecmat/vecmat.cpp',
          '2d/font_d2.cpp', '2d/scale_d2.cpp', 'texmap/ntmap_d2.cpp', 'texmap/scanline_d2.cpp',
          'texmap/tmapflat_d2.cpp']
D2 = ['ai', 'ai2', 'aipath', 'aistruct', 'automap', 'bm', 'cntrlcen', 'collide', 'config', 'controls',
      'credits', 'crypt', 'digi', 'digiobj', 'dumpmine', 'endlevel', 'escort', 'fireball', 'fuelcen', 'fvi',
      'game', 'gamecntl', 'gamefont', 'gamemine', 'gamepal', 'gamerend', 'gamesave', 'gameseg', 'gameseq',
      'gauges', 'hostage', 'hud', 'inferno', 'joydefs', 'kconfig', 'kmatrix', 'laser', 'lighting', 'menu',
      'mglobal', 'mission', 'morph', 'movie', 'multi', 'multibot', 'netmisc', 'network', 'newdemo',
      'newmenu', 'object', 'paging', 'physics', 'piggy', 'player', 'playsave', 'polyobj', 'powerup',
      'render', 'robot', 'scores', 'slew', 'state', 'switch', 'terrain', 'titles', 'vclip', 'wall', 'weapon']
D2_SRCS = ['main_d2/%s.cpp' % n for n in D2] + ['mve/%s.cpp' % n for n in
           ('decoder8', 'decoder16', 'mve_audio', 'mvelib', 'mveplay')]
GLUE = ['p4_video.cpp', 'p4_input.cpp', 'p4_sound.cpp', 'p4_music.cpp', 'p4_system.cpp']
CXX_RT = os.path.join(ROOT, "apps", "common", "odroid", "cxx_papp.c")

HOT = ['texmap/ntmap_d2.cpp', 'texmap/scanline_d2.cpp', 'texmap/tmapflat_d2.cpp', '3d/clipper.cpp',
       '3d/draw.cpp', '3d/points.cpp', '3d/interp.cpp', 'fix/fix.cpp', 'vecmat/vecmat.cpp', '2d/bitblt.cpp']
HOT_D2 = ['main_d2/render.cpp']

srcs = ([os.path.join(HERE, 'p4_main.cpp')] + [os.path.join(D1, f) for f in GLUE] + [CXX_RT]
        + [os.path.join(SHARED_CD, f) for f in SHARED] + [os.path.join(CD, f) for f in D2_SRCS])
cxx = ['-fno-exceptions', '-fno-rtti', '-fno-threadsafe-statics', '-std=gnu++17']
defs = ['-DBUILD_DESCENT2', '-DP4_DESCENT', '-DNDEBUG', '-DRELEASE']
quiet = ['-w']
per_file = {os.path.join(SHARED_CD, f): ['-O2'] for f in HOT}
per_file.update({os.path.join(CD, f): ['-O2'] for f in HOT_D2})
per_file[os.path.join(D1, 'p4_music.cpp')] = ['-O2']
for s in srcs:
    if s.endswith('.cpp'):
        per_file.setdefault(s, []).extend(cxx)

# includes: main_d2 + mve here first, then the shared tree and the glue headers
papp_build.build('descent2', srcs, includes=[CD, SHARED_CD, HERE, D1], libc=True,
                 app_cflags=defs + quiet + ['-Os'],
                 per_file_cflags=per_file,
                 extra_ldflags=['-Wl,--wrap=fopen', '-Wl,--wrap=remove'],
                 extra_libs=['-lstdc++', '-lsupc++'],
                 out_dir=os.path.join(ROOT, "build", "apps", "descent2"), icon_dir=HERE, version_dir=HERE)
