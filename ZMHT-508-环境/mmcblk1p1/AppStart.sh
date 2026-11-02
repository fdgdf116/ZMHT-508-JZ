
/run/media/mmcblk1p1/sar_storage_si5345_add_10ge.elf
cd /run/media/mmcblk1p1/

mkdir /run/media/mmcblk0p2/
mount /dev/mmcblk0p2 /run/media/mmcblk0p2/

#./sar_storage_si5345_add_10ge.elf

ifconfig eth0 mtu 9000

ifconfig eth0 192.168.2.100 up
ifconfig eth2 172.17.46.12 up

./vsftpd &

insmod mmap_drv.ko
#insmod uiodma_rx.ko
#insmod uiodma_tx.ko
insmod dma-proxy.ko 
#./804_super.elf &
#./temp_for_test.sh
./14_gxjly.elf &

#devmem 0xb000009c 32 2
#devmem 0xb001009c 32 2
#devmem 0xb002009c 32 2
#devmem 0xb003009c 32 2

#for test 
