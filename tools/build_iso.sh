#!/bin/bash
# Build Airlink OS (own kernel + built-in desktop) into out/airlinkos-1.1-x86_64.iso
set -e
SRC="$(cd "$(dirname "$0")/.." && pwd)"
OUT=/tmp/airlink-build
rm -rf "$OUT"; mkdir -p "$OUT"
cd "$SRC"

GCCINC=$(gcc -print-file-name=include)
CFLAGS="-std=gnu11 -O2 -g -ffreestanding -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -msse2 -mfpmath=sse -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-sign-compare -Wno-format-truncation -Wno-address-of-packed-member -Wno-missing-field-initializers -nostdinc -isystem $GCCINC -Iklibc/include -Iuserspace/include -Ikernel -I. -D__AIRLINK__"

OBJS=""
mkdir -p "$OUT/obj"
for f in kernel/ata.c kernel/cpu.c kernel/diskfs.c kernel/linux_compat.c kernel/fb.c kernel/fs.c kernel/hda.c kernel/lib.c kernel/main.c kernel/net.c kernel/pci.c kernel/ps2.c kernel/thread.c klibc/klibc.c userspace/lib/gfx.c userspace/lib/input.c userspace/lib/util.c userspace/apps/dm/main.c userspace/apps/session/main.c userspace/apps/session/term.c userspace/apps/session/files.c userspace/apps/session/settings.c userspace/apps/session/editor.c userspace/apps/session/calc.c userspace/apps/session/browser_app.c userspace/apps/browser/main.c userspace/apps/hello/main.c; do
  o="$OUT/obj/$(echo $f | tr '/' '_').o"
  if ! gcc $CFLAGS -c "$f" -o "$o"; then echo "COMPILE FAILED: $f"; FAIL=1; fi
  OBJS="$OBJS $o"
done
if [ -n "$FAIL" ]; then echo "=== build stopped after compile errors ==="; exit 1; fi
gcc -c kernel/arch/boot.s -o "$OUT/obj/boot.o"
OBJS="$OBJS $OUT/obj/boot.o"
gcc -T kernel/linker.ld -nostdlib -static -no-pie -Wl,-z,max-page-size=0x1000 -o "$OUT/airlinkos.elf" $OBJS -lgcc -Wl,--build-id=none
echo "kernel linked: $(ls -la $OUT/airlinkos.elf | awk '{print $5}') bytes"

# boot image (rootfs -> AIMG module)
python3 tools/mkairimg.py rootfs "$OUT/aurora.img"

# iso tree
ISO="$OUT/iso"
mkdir -p "$ISO/boot/grub"
cp "$OUT/airlinkos.elf" "$ISO/boot/airlinkos.elf"
cp "$OUT/aurora.img" "$ISO/boot/aurora.img"
cp iso/boot/grub/grub.cfg "$ISO/boot/grub/grub.cfg"
grub-mkrescue -o "$OUT/airlinkos.iso" "$ISO" >/dev/null 2>&1
mkdir -p "$SRC/out"
cp "$OUT/airlinkos.iso" "$SRC/out/airlinkos-1.1-x86_64.iso"
mkdir -p "$SRC/build"; cp "$OUT/airlinkos.elf" "$SRC/build/airlinkos.elf"
ls -la "$SRC/out/airlinkos-1.1-x86_64.iso"
