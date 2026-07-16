# 交叉编译工具链路径（保持原工具链名称，统一配置）
CROSS_COMPILE = /home/wang/ZMHT-Tool/aarch64-linux/bin/aarch64-linux-gnu-

# 原有的文件匹配逻辑不变
src = $(wildcard *.cpp)
csrc = $(wildcard *.c)
target = $(patsubst %.cpp,%.o,$(src))
ctarget = $(patsubst %.c,%.o,$(csrc))

# 原有的编译选项不变（保留 -O2 优化，其他参数不变）
path = -lpthread -L./include -ltinyxpath -I./include -O2 -fPIC

# 原有的目标规则不变
all: aserver aclient

aserver: ${target} ${ctarget}
	$(CROSS_COMPILE)g++ *.o ${path} -o aserver
	#cp aserver /mnt/hgfs/share/
	cp aserver /home/wang/ZMHT-Project/ZMHT-508-JZ/ZMHT-508-CUNCHU/source/zmht_508_20260716.elf
	rm main.o

aclient:

# C 文件编译规则：使用交叉编译器的 gcc
%.o:%.c
	$(CROSS_COMPILE)gcc -c $< -I./include

# C++ 文件编译规则：使用交叉编译器的 g++
%.o:%.cpp
	$(CROSS_COMPILE)g++ -c $< -I./include

.PHONY: clean all debug
clean: 
	-rm -rf *.o
	wc * | tail -1

# debug 目标：添加 DUBEG 宏（保留原拼写，与模板一致）
debug:
	$(CROSS_COMPILE)g++ *.o ${path} -DDUBEG -o aserver
