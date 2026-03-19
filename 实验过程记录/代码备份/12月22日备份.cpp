#include "cppjieba/Jieba.hpp"
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <chrono>
#include <queue>
#include <thread>
#include <mutex>
#include <unordered_set> 
#include <condition_variable>
#include <atomic>
#include <deque>
#include <unordered_map>
#include <iomanip>
#include <ctime>
#include <sstream>
#include <algorithm> // 用于 std::reverse
// --- 数据结构 ---
class SensitiveFilter {
private:
    std::unordered_set<std::string> dict;
public:
    // 从文件加载敏感词/停用词
    bool loadFromFile(const std::string& path) {
        std::ifstream file(path);
        if (!file.is_open()) return false;
        std::string word;
        while (std::getline(file, word)) {
            if (!word.empty()) dict.insert(word);
        }
        return true;
    }

    // 判断是否为敏感词
    bool isSensitive(const std::string& word) const {
        return dict.find(word) != dict.end();
    }

    size_t count() const { return dict.size(); }
};

struct WordRecord {
    std::chrono::system_clock::time_point timestamp;
    std::vector<std::string> words;
};

struct WordFreq {
    std::string word;
    int count;
    bool operator>(const WordFreq& other) const { return count > other.count; }
};

// --- 时间解析辅助函数 ---
std::chrono::system_clock::time_point parseTimestamp(const std::string& line) {
    int h, m, s;
    // 适配 [H:MM:SS] 格式
    if (sscanf(line.c_str(), "[%d:%d:%d]", &h, &m, &s) == 3) {
        int totalSeconds = h * 3600 + m * 60 + s;
        // 返回一个基于起始点的模拟时间
        return std::chrono::system_clock::from_time_t(totalSeconds);
    }
    return std::chrono::system_clock::now();
}

// --- 滑动窗口处理器 ---
class SlidingWindowTopK {
private:
    std::deque<WordRecord> window;
    std::unordered_map<std::string, int> freqMap;
    std::mutex mtx;
    std::chrono::seconds duration{std::chrono::minutes(10)};

    void cleanup(std::chrono::system_clock::time_point currentTime) {
        auto deadline = currentTime - duration;
        while (!window.empty() && window.front().timestamp < deadline) {
            for (const auto& w : window.front().words) {
                if (--freqMap[w] <= 0) freqMap.erase(w);
            }
            window.pop_front();
        }
    }

public:
	// 动态修改窗口并立即清理
    void updateDuration(int minutes, std::chrono::system_clock::time_point currentTime) {
        std::lock_guard<std::mutex> lock(mtx);
        duration = std::chrono::minutes(minutes);
        cleanup(currentTime);
        std::cout << "\n[系统通知] 窗口大小已动态调整为: " << minutes << " 分钟" << std::endl;
    }
    
    void addWords(const std::vector<std::string>& words, std::chrono::system_clock::time_point ts) {
        std::lock_guard<std::mutex> lock(mtx);
        cleanup(ts); 
        window.push_back({ts, words});
        for (const auto& w : words) freqMap[w]++;
    }

    std::vector<WordFreq> getTopK(size_t k, std::chrono::system_clock::time_point ts) {
        std::lock_guard<std::mutex> lock(mtx);
        cleanup(ts);
        std::priority_queue<WordFreq, std::vector<WordFreq>, std::greater<WordFreq>> minHeap;
        for (const auto& it : freqMap) {
            minHeap.push({it.first, it.second});
            if (minHeap.size() > k) minHeap.pop();
        }
        std::vector<WordFreq> result;
        while (!minHeap.empty()) {
            result.push_back(minHeap.top());
            minHeap.pop();
        }
        std::reverse(result.begin(), result.end());
        return result;
    }
    

};

// --- 全局变量 ---
std::queue<std::string> rawDataQueue;
std::mutex queueMtx;
std::condition_variable queueCv;
std::atomic<bool> isFinished{false};
cppjieba::Jieba* global_jieba = nullptr;
SlidingWindowTopK g_processor;
SensitiveFilter g_filter; 
std::chrono::system_clock::time_point last_ts;

void consumerWorker() {
    while (true) {
        std::string line;
        {
            std::unique_lock<std::mutex> lock(queueMtx);
            queueCv.wait(lock, [] { return !rawDataQueue.empty() || isFinished; });
            if (rawDataQueue.empty() && isFinished) break;
            line = std::move(rawDataQueue.front());
            rawDataQueue.pop();
        }

        auto ts = parseTimestamp(line);
        last_ts = ts; // 记录最后处理的时间戳供查询使用
        
        size_t pos = line.find(']');
		std::string content = (pos != std::string::npos) ? line.substr(pos + 1) : line;
        std::vector<std::string> words;
        global_jieba->Cut(content, words, true);
        
        std::vector<std::string> filtered;
        for(auto& w : words) {
            if(w.length() > 3&& !g_filter.isSensitive(w)) filtered.push_back(w); 
        }
        g_processor.addWords(filtered, ts);
    }
}

int main(int argc, char* argv[]) {
    // 1. 初始化分词器
    cppjieba::Jieba jieba("dict/jieba.dict.utf8", "dict/hmm_model.utf8", 
                          "dict/user.dict.utf8", "dict/idf.utf8", "dict/stop_words.utf8");
    global_jieba = &jieba;
    
    if (g_filter.loadFromFile("sensitive_words.txt")) {
        std::cout << "[系统] 成功加载敏感词库，条目数: " << g_filter.count() << std::endl;
    } else {
        std::cout << "[警告] 未找到 sensitive_words.txt，敏感词过滤将不生效。" << std::endl;
    }

    // 2. 确定数据来源
    std::string fileName = "键盘输入";
    bool useFile = (argc > 1);
    if (useFile) fileName = argv[1];

    // 3. 方案 B：启动前设置
    std::cout << "===========================================" << std::endl;
    std::cout << "当前待处理文件: " << fileName << std::endl;
    std::cout << "请输入初始滑动窗口大小 (分钟): ";
    int initialMins;
    if (!(std::cin >> initialMins)) initialMins = 10;
    std::cin.ignore((std::numeric_limits<std::streamsize>::max)(), '\n');
    
    g_processor.updateDuration(initialMins, std::chrono::system_clock::now());
    std::cout << "[确认] 窗口已设为 " << initialMins << " 分钟。按回车键开始处理..." << std::endl;
    std::cin.get();

    // 4. 启动消费者线程
    // 修改建议：我们将最终结果的打印放在 main 的末尾，但让主线程能够感知结束
    std::thread consumer(consumerWorker);
    
    // 5. 启动生产者线程
    std::thread producer([useFile, fileName]() {
        std::ifstream file;
        std::istream* inputSource = &std::cin;
        if (useFile) {
            file.open(fileName);
            if (!file.is_open()) { isFinished = true; queueCv.notify_all(); return; }
            inputSource = &file;
        }
        std::string line;
        while (std::getline(*inputSource, line)) {
            if (line.empty() || line[0] == '!') continue; 
            {
                std::lock_guard<std::mutex> lock(queueMtx);
                rawDataQueue.push(line);
            }
            queueCv.notify_one();
        }
        isFinished = true;
        queueCv.notify_all();
    });


    std::cout << ">> 正在处理中... 此时您仍可以输入 !window [分钟] 实时调整" << std::endl;
    std::cout << ">> 注意：处理完成后程序会自动显示结果并退出。" << std::endl;

    while (true) {

        if (isFinished && rawDataQueue.empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            break;
        }

        break; // 这里的 break 是为了演示逻辑，我们需要把下面的逻辑整合
    }

    std::thread inputThread([&]() {
        std::string cmd;
        while (std::getline(std::cin, cmd)) {
            if (cmd.find("!window") == 0) {
                int m = std::stoi(cmd.substr(8));
                g_processor.updateDuration(m, last_ts);
                std::cout << ">> [实时响应] 窗口已调整为 " << m << " 分钟。" << std::endl;
            } else if (cmd == "exit") {
                isFinished = true; // 强制结束
                break;
            }
        }
    });
    inputThread.detach(); // 分离指令线程，不影响主流程退出

    // 主线程只需要静静等待两个核心线程结束
    if (producer.joinable()) producer.join();
    if (consumer.joinable()) consumer.join();

    // 7. 自动展示最终结果
    auto topK = g_processor.getTopK(10, last_ts);
    std::cout << "\n===========================================" << std::endl;
    std::cout << "[处理完成] " << fileName << " 结束前结果:" << std::endl;
    for (const auto& wf : topK) {
        std::cout << wf.word << " (频次: " << wf.count << ")" << std::endl;
    }
    std::cout << "===========================================" << std::endl;
    std::cout << "程序将在 3 秒后自动关闭..." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(3));

    return 0;
}