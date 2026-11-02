umount -f /dev/mmcblk0p2

./mkfs.ext2 /dev/mmcblk0p2

mount /dev/mmcblk0p2 /run/media/mmcblk0p2
