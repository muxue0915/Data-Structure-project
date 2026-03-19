import os
import chardet # 需要先 pip install chardet

def convert_to_utf8(file_path):
    with open(file_path, 'rb') as f:
        data = f.read()
        # 自动检测当前文件的编码格式
        encoding = chardet.detect(data)['encoding']
        if encoding is None: encoding = 'gbk' # 默认为中文GBK

    if encoding.lower() != 'utf-8':
        print(f"转换 {file_path} 从 {encoding} 到 utf-8...")
        try:
            content = data.decode(encoding)
            with open(file_path, 'w', encoding='utf-8') as f:
                f.write(content)
        except Exception as e:
            print(f"转换失败: {e}")

# 处理当前目录下的 txt 文件
for filename in os.listdir('.'):
    if filename.endswith('.txt'):
        convert_to_utf8(filename)