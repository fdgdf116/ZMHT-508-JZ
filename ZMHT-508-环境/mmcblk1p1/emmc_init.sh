for var in 1 2 3 4
do
	umount /dev/mmcblk0p$var
done

fdisk /dev/mmcblk0 2>&1 1>/dev/null << EOF
d
1

d
2

d
3

d
4


w
EOF

fdisk /dev/mmcblk0 2>&1 1>/dev/null << EOF
n
p
1

+100M

n
p
2

+40G

n
p
3

+1000M

n
p
4

+1000M


w
EOF

for var in 1 3 4
do
	mkfs.vfat /dev/mmcblk0p$var
    mkdir /run/media/mmcblk0p$var
    mount /dev/mmcblk0p$var /run/media/mmcblk0p$var/
done

mkfs.ext2 /dev/mmcblk0p2
mount /dev/mmcblk0p2 /run/media/mmcblk0p2/

