#include "cppjieba/Jieba.hpp"
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <chrono>
#include <queue>
#include <thread>
#include <mutex>
#include <iomanip>
#include <condition_variable>
#include <atomic>

// --- 全局共享资源 ---
std::queue<std::string> dataQueue; 
std::mutex queueMutex;             
std::condition_variable queueCv;   
std::atomic<bool> isFinished{false};

// --- 全局 Jieba 实例指针 ---
cppjieba::Jieba* global_jieba = nullptr;
std::ofstream* global_out = nullptr;

// 辅助函数：拼接字符串
std::string Join(const std::vector<std::string>& items, const std::string& delim) {
    std::ostringstream oss;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i) oss << delim;
        oss << items[i];
    }
    return oss.str();
}

// 实际的数据处理逻辑 (消费者逻辑)
// 这里整合了原 demo.cpp 中的分词、标注和关键词抽取功能
void processData(const std::string& sentence, int lineIdx) {
    if (sentence.empty() || !global_jieba || !global_out) return;

    std::ofstream& out = *global_out;
    const size_t topk = 5;

    out << "[LINE " << lineIdx << "] " << sentence << "\n";

    // 1. 基本分词 (HMM)
    std::vector<std::string> words;
    global_jieba->Cut(sentence, words, true);
    out << "  Cut: " << Join(words, "/") << "\n";

    // 2. 词性标注
    std::vector<std::pair<std::string, std::string>> tagres;
    global_jieba->Tag(sentence, tagres);
    out << "  Tag: ";
    for (size_t i = 0; i < tagres.size(); ++i) {
        if (i) out << "/";
        out << tagres[i].first << "(" << tagres[i].second << ")";
    }
    out << "\n";

    // 3. 关键词抽取
    std::vector<cppjieba::KeywordExtractor::Word> keywordres;
    global_jieba->extractor.Extract(sentence, keywordres, topk);
    out << "  Keywords: ";
    for (size_t i = 0; i < keywordres.size(); ++i) {
        if (i) out << ", ";
        out << keywordres[i].word << ":" << std::fixed << std::setprecision(2) << keywordres[i].weight;
    }
    out << "\n\n";
    out.flush(); // 实时刷入文件，防止异常退出导致丢失
}

// 消费者线程函数
void consumerWorker() {
    int processedCount = 0;
    while (true) {
        std::string data;
        {
            std::unique_lock<std::mutex> lock(queueMutex);
            queueCv.wait(lock, []{ return !dataQueue.empty() || isFinished; });

            if (dataQueue.empty() && isFinished) break; 

            data = std::move(dataQueue.front());
            dataQueue.pop();
        } 
        
        processedCount++;
        processData(data, processedCount);
    }
}

int main(int argc, char* argv[]) {
    // 1. 初始化路径与文件
    std::string outputFile = "stream_output.txt";
    if (argc >= 2) outputFile = argv[1];

    // 初始化 Jieba (路径需根据实际情况调整)
    cppjieba::Jieba jieba(
        "dict/jieba.dict.utf8",
        "dict/hmm_model.utf8",
        "dict/user.dict.utf8",
        "dict/idf.utf8",
        "dict/stop_words.utf8"
    );
    jieba.InsertUserWord("中山大学计算机学院");
    global_jieba = &jieba;

    // 打开输出文件
    std::ofstream out(outputFile, std::ios::binary);
    if (!out.is_open()) {
        std::cerr << "Cannot open output file: " << outputFile << std::endl;
        return EXIT_FAILURE;
    }
    global_out = &out;

    out << "===== CppJieba Stream Processing Mode =====\n";
    std::cout << "Processor started. Reading from STDIN..." << std::endl;
    std::cout << "Output will be saved to: " << outputFile << std::endl;

    // 2. 启动消费者线程
    std::thread consumer(consumerWorker);

    // 3. 生产者循环 (从标准输入流读取)
    std::string line;
    int inputCount = 0;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        {
            std::lock_guard<std::mutex> lock(queueMutex);
            dataQueue.push(line);
        }
        queueCv.notify_one();
        inputCount++;
    }

    // 4. 收尾
    isFinished = true;
    queueCv.notify_all();

    if (consumer.joinable()) {
        consumer.join();
    }

    out << "===== Processing Completed. Total Lines: " << inputCount << " =====\n";
    out.close();

    std::cout << "Success: " << inputCount << " lines processed." << std::endl;
    return 0;
}
