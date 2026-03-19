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
#include <algorithm>
#include <windows.h>
#include <filesystem>
// --- 数据结构 ---

struct TrendResult {
    std::string word;
    int currentCount;
    int baselineCount;
    double growthRate; 
    std::string status;
};

struct WordFreq {
    std::string word;
    int count;
    bool operator>(const WordFreq& other) const { return count > other.count; }
};

struct WordRecord {
    std::chrono::system_clock::time_point timestamp;
    std::vector<std::string> words;
};

// --- 敏感词过滤 ---
class SensitiveFilter {
private:
    std::unordered_set<std::string> dict;
public:
    bool loadFromFile(const std::string& path) {
        std::ifstream file(path);
        if (!file.is_open()) return false;
        std::string word;
        while (std::getline(file, word)) {
            if (!word.empty()) dict.insert(word);
        }
        return true;
    }
    bool isSensitive(const std::string& word) const {
        return dict.find(word) != dict.end();
    }
    size_t count() const { return dict.size(); }
};

// --- 时间解析 ---
std::chrono::system_clock::time_point parseTimestamp(const std::string& line) {
    int h, m, s;
    if (sscanf(line.c_str(), "[%d:%d:%d]", &h, &m, &s) == 3) {
        int totalSeconds = h * 3600 + m * 60 + s;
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
    std::chrono::seconds duration{std::chrono::minutes(20)}; 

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
    void updateDuration(int minutes, std::chrono::system_clock::time_point currentTime) {
        std::lock_guard<std::mutex> lock(mtx);
        duration = std::chrono::minutes(minutes * 2);
        cleanup(currentTime);
        std::cout << "\n[系统] 数据保存周期已设为: " << minutes * 2 << " 分钟 (对比分析窗口为 " << minutes << " 分钟)" << std::endl;
    }

    void addWords(const std::vector<std::string>& words, std::chrono::system_clock::time_point ts) {
        std::lock_guard<std::mutex> lock(mtx);
        cleanup(ts); 
        window.push_back({ts, words});
        for (const auto& w : words) freqMap[w]++;
    }

    std::vector<TrendResult> analyzeTrends(std::chrono::system_clock::time_point ts, int windowMin) {
        std::lock_guard<std::mutex> lock(mtx);
        auto midPoint = ts - std::chrono::minutes(windowMin);
        auto startPoint = midPoint - std::chrono::minutes(windowMin);

        std::unordered_map<std::string, int> currentFreq;
        std::unordered_map<std::string, int> baselineFreq;

        for (const auto& record : window) {
            if (record.timestamp >= midPoint && record.timestamp <= ts) {
                for (const auto& w : record.words) currentFreq[w]++;
            } else if (record.timestamp >= startPoint && record.timestamp < midPoint) {
                for (const auto& w : record.words) baselineFreq[w]++;
            }
        }

        std::vector<TrendResult> results;
        for (auto const& [word, cCount] : currentFreq) {
            int bCount = (baselineFreq.count(word)) ? baselineFreq[word] : 0;
            // 修正后的增长率公式
            double growth = static_cast<double>(cCount - bCount) / (bCount + 2);
            
            std::string status;
            if (bCount == 0 && cCount >= 10) status = "✨ 新兴";
            else if (growth > 0.4) status = "🔥 飙升";
            else if (growth < -0.4) status = "❄️ 降温";
            else status = "🟢 平稳";

            results.push_back({word, cCount, bCount, growth, status});
        }
        return results;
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
int currentWindowMin = 10;

void saveResultsToCSV(const std::vector<WordFreq>& topK, 
                     std::unordered_map<std::string, TrendResult>& trendMap, 
                     std::chrono::system_clock::time_point ts) {
    std::ifstream checkFile("analysis_results.csv");
    bool isNewFile = !checkFile.good();
    checkFile.close();
    std::ofstream file("analysis_results.csv", std::ios::app); // 以追加模式打开
    if (!file.is_open()) {
        std::cerr << "无法打开 CSV 文件进行写入！" << std::endl;
        return;
    }
    if (isNewFile) {
        unsigned char bom[] = {0xEF, 0xBB, 0xBF};
        file.write(reinterpret_cast<char*>(bom), 3);
        file << "Time,Word,Count,Status,GrowthRate\n";
    }

    // 获取格式化时间字符串
    std::time_t tt = std::chrono::system_clock::to_time_t(ts);
    std::tm* local_tm = std::localtime(&tt);
    char timeStr[20];
    std::strftime(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S", local_tm);

    // 如果文件是空的，写入表头
    file.seekp(0, std::ios::end);
    if (file.tellp() == 0) {
        file << "Time,Word,Count,Status,GrowthRate\n";
    }

    // 写入 TopK 数据
    for (const auto& wf : topK) {
        file << timeStr << "," 
             << wf.word << "," 
             << wf.count << ",";
        
        if (trendMap.count(wf.word)) {
            auto& tr = trendMap[wf.word];
            file << tr.status << "," << std::fixed << std::setprecision(2) << tr.growthRate * 100 << "%\n";
        } else {
            file << "🟢 平稳,0%\n";
        }
    }
    file.close();
}

// --- 增强版结果展示 ---
void displayComprehensiveReport() {
    auto topK = g_processor.getTopK(10, last_ts);
    auto allTrends = g_processor.analyzeTrends(last_ts, currentWindowMin);
    
    // 将趋势映射到 Map 中方便查找
    std::unordered_map<std::string, TrendResult> trendMap;
    for (const auto& t : allTrends) trendMap[t.word] = t;

    std::cout << "\n" << std::string(15, '=') << " 综合词频与趋势分析报告 " << std::string(15, '=') << "\n";
    std::cout << std::left << std::setw(12) << "词汇" 
              << std::setw(10) << "累计频次" 
              << std::setw(10) << "当前状态" 
              << "增长率 (当前/基准)" << "\n";
    std::cout << std::string(60, '-') << "\n";

    for (const auto& wf : topK) {
        std::cout << std::left << std::setw(12) << wf.word 
                  << std::setw(10) << wf.count;
        
        if (trendMap.count(wf.word)) {
            auto& tr = trendMap[wf.word];
            if (std::abs(tr.growthRate) > 0.5 && tr.currentCount > 5) {
	            std::string growthStr = (tr.growthRate >= 0 ? "+" : "") + std::to_string((int)(tr.growthRate * 100)) + "%";
	            std::cout << std::left << std::setw(10) << tr.status << growthStr;
	        } else {
	            std::cout << std::left << std::setw(10) << "🟢 平稳" << " - ";
        }
        } else {
            std::cout << std::left << std::setw(10) << "🟢 平稳" << "0% (0/0)";
        }
        std::cout << "\n";
        
        saveResultsToCSV(topK, trendMap, last_ts);
   	    std::cout << "[系统] 结果已实时持久化至 analysis_results.csv" << std::endl;
    }
    
    // 额外显示不在 Top10 但突然爆发的“新兴”词汇
    std::cout << "\n[实时发现的新兴热点]: ";
    bool foundNew = false;
    for (const auto& t : allTrends) {
        if (t.status == "✨ 新兴" && t.currentCount >= 3) {
            std::cout << t.word << "(" << t.currentCount << ") ";
            foundNew = true;
        }
    }
    if (!foundNew) std::cout << "暂无";
    std::cout << "\n" << std::string(60, '=') << std::endl;
}

void consumerWorker() {
    // 静态变量用于在多次循环间保持状态
    static auto start_time = std::chrono::system_clock::now();
    static int line_count = 0;
    static int last_report_milestone = 0; 
    
    // 设定每隔多少行生成一次持久化报告 (100行=1分钟，500行=5分钟)
    const int REPORT_INTERVAL_LINES = 500; 

    while (true) {
        std::string line;
        {
            std::unique_lock<std::mutex> lock(queueMtx);
            queueCv.wait(lock, [] { return !rawDataQueue.empty() || isFinished; });
            
            // 如果队列空了且生产结束，退出前最后保存一次
            if (rawDataQueue.empty() && isFinished) {
                if (line_count > 0) {
                    std::cout << "\n[系统] 正在生成最终数据快照..." << std::endl;
                    displayComprehensiveReport();
                }
                break;
            }
            
            line = std::move(rawDataQueue.front());
            rawDataQueue.pop();
        }

        // --- 1. 时间模拟逻辑 ---
        // 基于行数模拟时间戳
        auto ts = start_time + std::chrono::minutes(line_count / 100);
        last_ts = ts;
        line_count++;

        // --- 2. 文本解析与分词 ---
        size_t pos = line.find(']');
        std::string content = (pos != std::string::npos) ? line.substr(pos + 1) : line;
        
        std::vector<std::string> words;
        global_jieba->Cut(content, words, true);

        // --- 3. 过滤与存储 ---
        std::vector<std::string> filtered;
        for(auto& w : words) {
            // UTF-8下，长度 > 3 通常过滤掉单字和短词
            if(w.length() > 3 && !g_filter.isSensitive(w)) {
                filtered.push_back(w);
            }
        }
        g_processor.addWords(filtered, ts);

        // --- 4. 周期性持久化触发 (任务一核心) ---
        // 每当模拟时间走过 REPORT_INTERVAL_LINES 行时，自动保存一次 CSV
        if (line_count - last_report_milestone >= REPORT_INTERVAL_LINES) {
            displayComprehensiveReport();
            last_report_milestone = line_count;
        }
    }
}

int main(int argc, char* argv[]) {
	
	SetConsoleOutputCP(65001);
    SetConsoleCP(65001);
    cppjieba::Jieba jieba("dict/jieba.dict.utf8", "dict/hmm_model.utf8", 
                          "dict/user.dict.utf8", "dict/idf.utf8", "dict/stop_words.utf8");
    global_jieba = &jieba;
    g_filter.loadFromFile("sensitive_words.txt");

    std::string fileName;
    if (argc > 1) {
        fileName = argv[1];
    } else {
        std::cout << "请输入要处理的文件名 (支持拖拽文件到此窗口): ";
        std::getline(std::cin, fileName);
        
        // --- 新增逻辑：去除路径前后的双引号 ---
        if (!fileName.empty() && fileName.front() == '"') {
            fileName.erase(0, 1); // 删掉开头的 "
        }
        if (!fileName.empty() && fileName.back() == '"') {
            fileName.pop_back(); // 删掉结尾的 "
        }
        // ------------------------------------
    }

    // 2. 检查文件是否存在
    std::ifstream testFile(fileName);
    if (!testFile.is_open()) {
        std::cerr << "[错误] 无法打开文件: " << fileName << "，请检查文件是否存在。" << std::endl;
        std::this_thread::sleep_for(std::chrono::seconds(3));
        return 1;
    }
    testFile.close();
    std::cout << "请输入初始分析窗口大小 (分钟): ";
    std::cin >> currentWindowMin;
    std::cin.ignore(1000, '\n');
    g_processor.updateDuration(currentWindowMin, std::chrono::system_clock::now());

    std::thread consumer(consumerWorker);
    std::thread producer([&]() {
        std::ifstream file(fileName);
        if (!file.is_open()) { isFinished = true; queueCv.notify_all(); return; }
        std::string line;
        while (std::getline(file, line)) {
            if (line.empty()) continue; 
            {
                std::lock_guard<std::mutex> lock(queueMtx);
                rawDataQueue.push(line);
            }
            queueCv.notify_one();
        }
        isFinished = true;
        queueCv.notify_all();
    });
    
    auto start = std::chrono::high_resolution_clock::now();

    if (producer.joinable()) producer.join();
    if (consumer.joinable()) consumer.join();

    // 运行结束，输出最终的综合报告
    displayComprehensiveReport();
    
    auto end = std::chrono::high_resolution_clock::now();
	std::chrono::duration<double> diff = end - start;
	std::cout << "总处理时间: " << diff.count() << " 秒" << std::endl;

    std::cout << "程序将在 5 秒后关闭..." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(5));
    return 0;
}