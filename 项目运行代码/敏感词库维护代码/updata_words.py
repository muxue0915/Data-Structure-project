import requests
import os

# 定义停用词和敏感词的在线源 (GitHub 常用仓库)
SOURCES = [
    # 百度停用词表
    "https://raw.githubusercontent.com/goto456/stopwords/master/baidu_stopwords.txt",
    # 哈工大停用词表
    "https://raw.githubusercontent.com/goto456/stopwords/master/hit_stopwords.txt",
    # 基础中文词库 (可根据需要添加更多)
    "https://raw.githubusercontent.com/goto456/stopwords/master/cn_stopwords.txt"
]

# 你也可以手动添加一些业务相关的词
MANUAL_WORDS = [
    "哈哈哈", "呵呵", "打卡", "支持", "点赞", "主播", "投币", "转发"
]

import requests
import os

# 定义停用词和敏感词的在线源 (GitHub 常用仓库)
SOURCES = [
    # 百度停用词表
    "https://raw.githubusercontent.com/goto456/stopwords/master/baidu_stopwords.txt",
    # 哈工大停用词表
    "https://raw.githubusercontent.com/goto456/stopwords/master/hit_stopwords.txt",
    # 基础中文词库 (可根据需要添加更多)
    "https://raw.githubusercontent.com/goto456/stopwords/master/cn_stopwords.txt"
]

# 你也可以手动添加一些业务相关的词
MANUAL_WORDS = [
    "哈哈哈", "呵呵", "打卡", "支持", "点赞", "主播", "投币", "转发"
]

def download_and_merge():
    # --- 关键路径处理 ---
    # 获取脚本所在的文件夹绝对路径
    script_dir = os.path.dirname(os.path.abspath(__file__))
    # 强制将文件名拼接到脚本所在文件夹下
    output_path = os.path.join(script_dir, "sensitive_words.txt")
    
    all_words = set(MANUAL_WORDS)
    print(f"正在从网络下载词库...")

    for url in SOURCES:
        try:
            response = requests.get(url, timeout=10)
            if response.status_code == 200:
                content = response.content.decode('utf-8')
                words = content.splitlines()
                all_words.update([w.strip() for w in words if w.strip()])
                print(f"成功加载: {url.split('/')[-1]}")
        except Exception as e:
            print(f"下载失败 ({url.split('/')[-1]}): 网络连接超时")

    # 写入文件
    print(f"\n合并完成，总计 {len(all_words)} 条词汇")
    with open(output_path, "w", encoding="utf-8") as f:
        for word in sorted(list(all_words)):
            f.write(word + "\n")
            
    print(f"--- 成功！文件已保存在脚本同级目录 ---")
    print(f"具体路径: {output_path}")

if __name__ == "__main__":
    download_and_merge()