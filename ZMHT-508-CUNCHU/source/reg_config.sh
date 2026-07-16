#!/bin/bash
set -euo pipefail

# ====================== 全局配置 ======================
# 寄存器位宽（32位）
BUS_WIDTH=32
# 匹配XML delay=0：使用100微秒短延时
DELAY_ZERO="usleep 100"
# DMA核心配置长延时（对应XML 1000单位延时）
LONG_DELAY="sleep 1"

# ====================== CH1通道寄存器配置（与XML完全一致）======================
# 通道1寄存器地址与配置值
CH1_REG_LIST=(
    # 格式: 地址:值
    "0x00A2000800:0x00004204"  # col_valid_len_inner
    "0x00A2000804:0x00006306"  # col_invalid_len_inner
    "0x00A2000808:0x00000005"  # src_mode_inner
    "0x00A200080C:0x00000001"  # src_sel
    "0x00A2000810:0x00000001"  # rx_en
    "0x00A2000814:0x00000000"  # inner_m_axis_tready_config
    "0x00A2000818:0x00000000"  # stream_in_find_last
    "0x00A200081C:0x00000001"  # pack_head_en
    "0x00A2000820:0x00000000"  # logic_chan_num
    "0x00A2000824:0x00008000"  # timeout_cnt_low
    "0x00A2000828:0x00000000"  # timeout_cnt_high
    "0x00A200082C:0x00000400"  # pack_length
    "0x00A2000830:0x00000005"  # pack_neg_time
)

# ====================== DMA核心寄存器配置 ======================
DMA_BASE_REG=(
    "0x00A200004C:0x00400000"  # col_valid_len_dma
    "0x00A2000050:0x00000002"  # col_invalid_len_dma
    "0x00A2000054:0x00000001"  # m_axis_on_config
    "0x00A2000058:0x00000001"  # byt_ord_adj
)
# DMA使能寄存器
REG_DMA_START="0x00A2000048"
VAL_DMA_EN="0x00000001"
REG_STORAGE_RX="0x00A2000040"
VAL_STORAGE_EN="0x00000001"

# ====================== 通用寄存器写入函数 ======================
write_reg() {
    local addr=$1
    local val=$2
    echo "devmem 写入 -> 地址: ${addr}  值: ${val}"
    devmem "${addr}" "${BUS_WIDTH}" "${val}"
}

# ====================== 脚本主逻辑 ======================
echo "============================================================"
echo "       CH1通道初始化 + DMA启动脚本 (devmem版) "
echo "============================================================"

# 检查root权限
if [ "$(id -u)" -ne 0 ]; then
    echo "错误：必须使用 root 权限执行脚本，命令：sudo $0"
    exit 1
fi

# 步骤1：配置CH1全量寄存器
echo -e "\n[1/3] 开始配置 CH1 通道寄存器（delay=0）..."
for reg in "${CH1_REG_LIST[@]}"; do
    # 分割地址和值
    addr=$(echo "${reg}" | cut -d':' -f1)
    val=$(echo "${reg}" | cut -d':' -f2)
    write_reg "${addr}" "${val}"
    ${DELAY_ZERO}
done
echo "CH1 通道寄存器配置完成！"

# 步骤2：配置DMA基础寄存器
echo -e "\n[2/3] 开始配置 DMA 基础寄存器..."
for reg in "${DMA_BASE_REG[@]}"; do
    addr=$(echo "${reg}" | cut -d':' -f1)
    val=$(echo "${reg}" | cut -d':' -f2)
    write_reg "${addr}" "${val}"
    ${DELAY_ZERO}
done
echo "DMA 基础寄存器配置完成！"

# 步骤3：启动DMA核心模块
echo -e "\n[3/3] 启动DMA传输引擎并使能接收通道..."
${LONG_DELAY}
write_reg "${REG_DMA_START}" "${VAL_DMA_EN}"

${LONG_DELAY}
write_reg "${REG_STORAGE_RX}" "${VAL_STORAGE_EN}"

echo -e "\n============================================================"
echo "               脚本执行完成：CH1初始化 + DMA已启动 "
echo "============================================================"