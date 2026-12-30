#!/bin/bash
K=/mnt/c/Users/Noah/Documents/Airlinkos/build/vmlinuz
for t in t1 t2; do
  timeout 12 qemu-system-x86_64 -m 1024 -kernel "$K" -initrd "/tmp/$t.img" -append "console=ttyS0 rdinit=/init loglevel=4" -display none -serial "file:/tmp/$t.log" -no-reboot >/dev/null 2>&1
  echo "== $t: hello=$(grep -c HELLO_INITRAMFS_OK /tmp/$t.log) panic=$(grep -c panic /tmp/$t.log)"
  grep -i -E "initramfs|unpack|Failed|error" "/tmp/$t.log" | head -5
done
