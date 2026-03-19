# 文件名: data_source.py
import time
import sys
import random

messages = [
    "User login success",
    "Error: Connection timeout",
    "Warning: High memory usage",
    "Data upload complete",
    "Heartbeat signal"
]

try:
    while True:
        # 随机选择一条消息
        msg = random.choice(messages)
        # 生成模拟数据
        output = f"ID:{random.randint(1000,9999)} MSG:{msg}"
        
        # 打印到标准输出
        # flush=True 非常重要！它确保数据立即发送，而不是滞留在缓冲区
        print(output, flush=True)
        
        # 模拟产生数据的间隔
        time.sleep(1.0)
except KeyboardInterrupt:
    sys.stderr.write("模拟源停止。\n")