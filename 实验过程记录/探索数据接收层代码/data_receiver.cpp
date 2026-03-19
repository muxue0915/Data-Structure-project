/**
 * 文件名: stream_processor_buffered.cpp
 * 编译命令: g++ -o processor stream_processor_buffered.cpp -pthread
 * 注意: Linux/macOS 下需要加 -pthread 链接线程库
 */

#include <iostream>
#include <string>
#include <vector>
#include <chrono>
#include <ctime>
#include <queue>              // 引入队列
#include <thread>             // 引入线程
#include <mutex>              // 引入互斥锁
#include <condition_variable> // 引入条件变量
#include <atomic>             // 引入原子操作

// --- 全局共享资源 ---
std::queue<std::string> dataQueue; // 缓冲队列
std::mutex queueMutex;             // 保护队列的锁
std::condition_variable queueCv;   // 用于通知消费者有新数据
std::atomic<bool> isFinished{false}; // 标记输入流是否结束

// 获取当前时间戳
std::string getCurrentTime() {
    auto now = std::chrono::system_clock::now();
    std::time_t now_c = std::chrono::system_clock::to_time_t(now);
    char buffer[100];
    if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", std::localtime(&now_c))) {
        return std::string(buffer);
    }
    return "";
}

// 实际的数据处理逻辑 (消费者逻辑)
void processData(const std::string& data) {
    if (data.empty()) return;
    
    // 模拟耗时操作，例如休眠 10ms，展示缓冲区的必要性
    // std::this_thread::sleep_for(std::chrono::milliseconds(10)); 

    std::cout << "[" << getCurrentTime() << "] 处理线程ID:" << std::this_thread::get_id() 
              << " | 数据: " << data 
              << " | 长度: " << data.length() << std::endl;
}

// 消费者线程函数：不断从队列取数据处理
void consumerWorker() {
    while (true) {
        std::string data;
        
        // --- 进入临界区 ---
        {
            std::unique_lock<std::mutex> lock(queueMutex);
            
            // 等待条件：队列不为空 OR 输入流已结束
            queueCv.wait(lock, []{ return !dataQueue.empty() || isFinished; });

            // 如果队列空了且输入流结束了，说明任务全部完成，退出循环
            if (dataQueue.empty() && isFinished) {
                break; 
            }

            // 取出数据
            data = std::move(dataQueue.front());
            dataQueue.pop();
        } 
        // --- 离开临界区 (解锁) ---
        // 注意：processData 应该在锁外执行，否则无法实现并行优势
        
        processData(data);
    }
}

int main() {
    // 优化 I/O
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    // 1. 启动消费者线程
    std::thread consumer(consumerWorker);

    std::string line;
    int lineCount = 0;

    // 2. 生产者循环 (主线程)
    while (std::getline(std::cin, line)) {
        {
            // 加锁将数据推入队列
            std::lock_guard<std::mutex> lock(queueMutex);
            dataQueue.push(line);
        } // 锁在这里自动释放
        
        // 通知消费者有新数据
        queueCv.notify_one(); 
        
        lineCount++;
    }

    // 3. 标记结束并通知
    std::cout << "主线程：输入流结束 (共读取 " << lineCount << " 行)，等待消费者处理剩余数据..." << std::endl;
    
    isFinished = true;
    queueCv.notify_all(); // 唤醒消费者检查 isFinished 标志

    // 4. 等待消费者线程结束
    if (consumer.joinable()) {
        consumer.join();
    }

    std::cout << "程序安全退出。" << std::endl;
    return 0;
}
