#pragma once
#include <QDateTime>
#include <QUuid>
#include <QDebug>
#include <cmath>
#include <QDir>
#include <QFile>
#include <QString>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <functional>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

/** @brief CSV记录器：单独一个后台线程把AI数据块按行写入CSV，按采集时间每5秒滚动一个新文件。
 * 采集线程只做拷贝并入队，磁盘IO全部由记录线程承担；入队即深拷贝，读侧缓冲随即被复用不受影响。
 * 队列满时入队阻塞形成背压，保证落盘数据不缺块。文件名jy5323_启动时间_partNNNNN.csv，
 * 列为Index、Time_s、AI00～AI31，时间=样本序号/实际采样率，与C#版CSV格式一致。
 * @note 数字按C默认区域格式化（小数点.，6位小数），进程内未调用setlocale不受系统区域影响。 */
class CsvRecorder {
public:
    /** @brief 每个CSV文件覆盖的采集时长（秒）。 */
    static constexpr double kSecondsPerFile = 5.0;
    /** @brief 创建输出目录并启动写盘线程。
     * @param directory CSV输出目录，不存在则创建。 @param rate 驱动返回的实际采样率（S/s/通道）。
     * @param channels 通道数，决定每行电压列数。 */
    CsvRecorder(const QString& directory, double rate, int channels)
        : rate_(rate), channels_(channels), directory_(directory) {
        if(!std::isfinite(rate) || rate<=0 || channels<1 || channels>32) throw std::invalid_argument("Invalid CSV recorder format");
        if(!QDir().mkpath(directory)) throw std::runtime_error("Cannot create CSV directory");
        stamp_ = (QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz")+"_"+QUuid::createUuid().toString(QUuid::Id128)).toStdString();
        worker_ = std::thread(&CsvRecorder::run, this);
    }
    /** @brief 收尾：通知不再有新数据、排空队列并关闭当前文件；应在停采后调用。 */
    ~CsvRecorder() { completeAndWait(); }
    CsvRecorder(const CsvRecorder&) = delete;
    CsvRecorder& operator=(const CsvRecorder&) = delete;
    /** @brief 新CSV文件创建后的回调（在记录线程调用；GUI用法下转成Qt信号即自动排队回主线程）。
     *  桌面版据此显示当前文件路径；构造后、首个数据块入队前设置。 */
    std::function<void(const QString&)> onFileOpened;
    /** @brief CSV文件关闭落盘后的回调，参数为文件路径与写入行数（调用线程同上）。
     *  默认无回调时按ASCII打印（避免非UTF-8控制台乱码）。 */
    std::function<void(const QString&, long long)> onFileClosed;
    /** @brief 拷贝并入队一个数据块，磁盘IO交给记录线程。
     * @param block 交错电压缓冲，行×channels连续存放。 @param rows 块内行数。
     * @param firstSample 块首样本的全局序号（累计点数，未含本块）。
     * @throws std::runtime_error 写盘线程已停止，无法继续记录。 */
    std::function<void(const QString&)> onError;
    void enqueue(const double* block, int rows, long long firstSample) {
        if(!block || rows<=0 || rows>200000 || firstSample<0) throw std::invalid_argument("Invalid recorder block");
        std::vector<double> copy(block, block + size_t(rows) * size_t(channels_)); // 深拷贝：入队后读侧缓冲即可复用
        std::unique_lock<std::mutex> lock(mutex_);
        const size_t bytes=copy.size()*sizeof(double);
        if(!notFull_.wait_for(lock,std::chrono::seconds(2),[&] { return failed_ || completed_ || (queue_.size()<kCapacity && (queue_.empty() || queuedBytes_+bytes<=64*1024*1024)); }))
            throw std::runtime_error("CSV recording backpressure exceeded two seconds");
        if (failed_ || completed_) throw std::runtime_error("CSV写入线程已停止，无法继续记录");
        queue_.push_back(Block{std::move(copy), firstSample});
        queuedBytes_+=bytes;
        lock.unlock();
        notEmpty_.notify_one();
    }
    /** @brief 通知不再有新数据并等待写盘线程排空收尾，可重复调用。 */
    void completeAndWait() {
        { std::lock_guard<std::mutex> lock(mutex_); completed_=true; }
        notEmpty_.notify_all();
        notFull_.notify_all();
        if(worker_.joinable()) worker_.join();
    }

private:
    void fail(const QString& message) {
        { std::lock_guard<std::mutex> lock(mutex_); failed_=true; }
        notFull_.notify_all();
        qCritical().noquote()<<"CSV recording failed:"<<message;
        try { if(onError) onError(message); } catch(...) { qCritical("Recorder error callback failed"); }
    }
    struct Block { std::vector<double> data; long long firstSample; }; ///< 一块待写盘数据
    static constexpr size_t kCapacity = 256; ///< 积压上限（块），超出说明磁盘跟不上
    /** @brief 记录线程主体：逐块逐行写入，行时间跨过5秒边界即滚动新文件。 */
    void run() {
        QFile file; QString filePath; long long fileIndex = -1, rows = 0;
        try {
            while (true) {
                Block block;
                {
                    std::unique_lock<std::mutex> lock(mutex_);
                    notEmpty_.wait(lock, [&] { return !queue_.empty() || completed_; });
                    if (queue_.empty()) break; // 已通知完成且队列排空
                    queuedBytes_-=queue_.front().data.size()*sizeof(double);
                    block = std::move(queue_.front());
                    queue_.pop_front();
                }
                notFull_.notify_one();
                writeBlock(file, filePath, fileIndex, rows, block);
            }
        } catch(const std::exception& error) { fail(QString::fromUtf8(error.what())); }
        catch(...) { fail(QStringLiteral("Unknown CSV recorder exception")); }
        try { closeFile(file, filePath, rows); } catch(...) { fail(QStringLiteral("CSV closing callback failed")); }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            done_ = true;
        }
        doneCv_.notify_all();
    }
    /** @brief 写入一个数据块：逐行判定5秒边界，跨过即关旧文件开新文件。 */
    void writeBlock(QFile& file, QString& filePath, long long& fileIndex, long long& rows, const Block& block) {
        const int rowCount = int(block.data.size() / size_t(channels_));
        std::string line;
        char cell[32];
        for (int row = 0; row < rowCount; ++row) {
            const long long sample = block.firstSample + row;
            const long long index = static_cast<long long>(sample / (rate_ * kSecondsPerFile)); // 文件号=采集时间/每文件秒数
            if (index != fileIndex) {
                closeFile(file, filePath, rows);
                openFile(file, filePath, fileIndex, rows, index);
            }
            line = std::to_string(sample);
            line += ','; line += std::to_string(sample / rate_);
            const size_t base = size_t(row) * size_t(channels_);
            for (int channel = 0; channel < channels_; ++channel) {
                std::snprintf(cell, sizeof cell, ",%.6f", block.data[base + channel]);
                line += cell;
            }
            line += '\n';
            if (file.write(line.data(), qint64(line.size())) != qint64(line.size()))
                throw std::runtime_error("CSV写入文件失败：" + filePath.toStdString());
            ++rows;
        }
    }
    /** @brief 打开第index个CSV文件并写表头（Index、Time_s、AI00～AI31）。 */
    void openFile(QFile& file, QString& filePath, long long& fileIndex, long long& rows, long long index) {
        filePath = QDir(directory_).filePath(QString("jy5323_%1_part%2.csv")
            .arg(QString::fromStdString(stamp_)).arg(index, 5, 10, QChar('0')));
        file.setFileName(filePath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            throw std::runtime_error("无法创建CSV文件：" + filePath.toStdString());
        std::string header = "Index,Time_s";
        char cell[8];
        for (int channel = 0; channel < channels_; ++channel) {
            std::snprintf(cell, sizeof cell, ",AI%02d", channel);
            header += cell;
        }
        header += '\n';
        if (file.write(header.data(), qint64(header.size())) != qint64(header.size()))
            throw std::runtime_error("CSV写入文件失败：" + filePath.toStdString());
        if (onFileOpened) onFileOpened(filePath);
        fileIndex = index;
        rows = 0;
    }
    /** @brief 关闭当前文件；文件未打开时什么都不做。 */
    void closeFile(QFile& file, const QString& filePath, long long rows) {
        if (!file.isOpen()) return;
        const bool flushed = file.flush();
        file.close();
        if (!flushed) throw std::runtime_error("CSV flush failed");
        if (onFileClosed) onFileClosed(filePath, rows);
        else std::cout << "CSV closed: " << filePath.toStdString() << " rows=" << rows << std::endl; // ASCII：避免非UTF-8控制台乱码
    }

    double rate_;       ///< 实际采样率（S/s/通道）
    int channels_;      ///< 通道数
    QString directory_; ///< 输出目录
    std::string stamp_; ///< 启动时间戳（文件名用）
    std::deque<Block> queue_; ///< 待写盘队列（有界）
    std::mutex mutex_;
    std::condition_variable notFull_, notEmpty_, doneCv_;
    size_t queuedBytes_=0;
    std::thread worker_;
    bool completed_ = false; ///< 已通知不再有新数据
    bool failed_ = false;    ///< 写盘线程已失败
    bool done_ = false;      ///< 写盘线程已收尾
};
