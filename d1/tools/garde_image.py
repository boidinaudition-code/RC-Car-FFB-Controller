"""Garde PlatformIO sur le binaire combiné, après elf2bin (pas sur la taille ELF)."""
from pathlib import Path
import runpy

Import('env')


def check_image(source, target, env):
    path = Path(target[0].get_abspath())
    try:
        check = runpy.run_path(env.subst('$PROJECT_DIR/tools/controle_image.py'))
        data = path.read_bytes()
        check['verify'](data, report=False)
        print(f"D1 image OK : {len(data)} octets ; limite {check['LIMIT']:#x} (fin exclusive)")
    except Exception:
        path.unlink(missing_ok=True)  # Ne jamais laisser un firmware.bin refusé.
        raise


image = env.File('$BUILD_DIR/${PROGNAME}.bin')
env.NoCache(image)
env.AlwaysBuild(image)
env.AddPostAction(image, check_image)

# Les diagnostics du D1 utilisent uniquement %s, %d et %u. Le calcul du filtre
# utilise toujours des flottants. Seul leur formatage dans newlib est retiré.
flags = list(env['LINKFLAGS'])
for symbol in ('_printf_float', '_scanf_float'):
    if symbol in flags:
        pos = flags.index(symbol)
        if pos > 0 and flags[pos - 1] == '-u':
            del flags[pos - 1:pos + 1]
env.Replace(LINKFLAGS=flags)
