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
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

/** @brief 二进制记录器：float32 交织流（体积≈CSV的1/4、写盘压力小），与CsvRecorder同线程模型。
 * 文件 jy5323_启动时间_partNNNNN.dat，每5秒滚动；文件头：
 *   magic "JY5323B\0"(8字节) | uint32 channels | double rate | int64 本文件首样本全局序号
 * 数据块为 行×channels 的 float32 连续存放（小端）。 */
class BinRecorder {
public:
    static constexpr double kSecondsPerFile = 5.0;
    static constexpr char kMagic[8] = "JY5323B";

    BinRecorder(const QString& directory, double rate, int channels)
        : rate_(rate), channels_(channels), directory_(directory) {
        if(!std::isfinite(rate) || rate<=0 || channels<1 || channels>32) throw std::invalid_argument("Invalid BIN recorder format");
        if(!QDir().mkpath(directory)) throw std::runtime_error("Cannot create BIN directory");
        stamp_ = (QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz")+"_"+QUuid::createUuid().toString(QUuid::Id128)).toStdString();
        worker_ = std::thread(&BinRecorder::run, this);
    }
    ~BinRecorder() { completeAndWait(); }
    BinRecorder(const BinRecorder&) = delete;
    BinRecorder& operator=(const BinRecorder&) = delete;

    std::function<void(const QString&)> onFileOpened;
    std::function<void(const QString&, long long)> onFileClosed; ///< 行数

    std::function<void(const QString&)> onError;
    void enqueue(const double* block, int rows, long long firstSample) {
        if(!block || rows<=0 || rows>200000 || firstSample<0) throw std::invalid_argument("Invalid recorder block");
        std::vector<float> copy(size_t(rows) * size_t(channels_)); // double→float在入队侧一次完成，记录线程纯IO
        for (size_t i = 0; i < copy.size(); ++i) copy[i] = float(block[i]);
        std::unique_lock<std::mutex> lock(mutex_);
        const size_t bytes=copy.size()*sizeof(float);
        if(!notFull_.wait_for(lock,std::chrono::seconds(2),[&] { return failed_ || completed_ || (queue_.size()<kCapacity && (queue_.empty() || queuedBytes_+bytes<=64*1024*1024)); }))
            throw std::runtime_error("BIN recording backpressure exceeded two seconds");
        if (failed_ || completed_) throw std::runtime_error("BIN写入线程已停止，无法继续记录");
        queue_.push_back(Block{std::move(copy), firstSample});
        queuedBytes_+=bytes;
        lock.unlock();
        notEmpty_.notify_one();
    }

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
        qCritical().noquote()<<"BIN recording failed:"<<message;
        try { if(onError) onError(message); } catch(...) { qCritical("Recorder error callback failed"); }
    }
    struct Block { std::vector<float> data; long long firstSample; };
    static constexpr size_t kCapacity = 256;

    void run() {
        QFile file; QString filePath; long long fileIndex = -1, rows = 0;
        try {
            while (true) {
                Block block;
                {
                    std::unique_lock<std::mutex> lock(mutex_);
                    notEmpty_.wait(lock, [&] { return !queue_.empty() || completed_; });
                    if (queue_.empty()) break;
                    queuedBytes_-=queue_.front().data.size()*sizeof(float);
                    block = std::move(queue_.front());
                    queue_.pop_front();
                }
                notFull_.notify_one();
                const int rowCount = int(block.data.size() / size_t(channels_));
                for (int row = 0; row < rowCount; ++row) {
                    const long long sample = block.firstSample + row;
                    const long long index = static_cast<long long>(sample / (rate_ * kSecondsPerFile));
                    if (index != fileIndex) {
                        closeFile(file, filePath, rows);
                        openFile(file, filePath, fileIndex, rows, index, sample);
                    }
                    if (file.write(reinterpret_cast<const char*>(block.data.data()) + size_t(row) * size_t(channels_) * sizeof(float),
                                   qint64(size_t(channels_) * sizeof(float))) != qint64(size_t(channels_) * sizeof(float)))
                        throw std::runtime_error("BIN写入文件失败：" + filePath.toStdString());
                    ++rows;
                }
            }
        } catch(const std::exception& error) { fail(QString::fromUtf8(error.what())); }
        catch(...) { fail(QStringLiteral("Unknown BIN recorder exception")); }
        try { closeFile(file, filePath, rows); } catch(...) { fail(QStringLiteral("BIN closing callback failed")); }
        std::lock_guard<std::mutex> lock(mutex_);
        done_ = true;
        doneCv_.notify_all();
    }

    void openFile(QFile& file, QString& filePath, long long& fileIndex, long long& rows, long long index, long long firstSample) {
        filePath = QDir(directory_).filePath(QString("jy5323_%1_part%2.dat")
            .arg(QString::fromStdString(stamp_)).arg(index, 5, 10, QChar('0')));
        file.setFileName(filePath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            throw std::runtime_error("无法创建BIN文件：" + filePath.toStdString());
        const char magic[8] = "JY5323B";
        const quint32 ch = quint32(channels_);
        const double rate = rate_;
        const qint64 first = firstSample;
        // 逐字段小端写入（禁用结构体整体写——其对齐填充依赖编译器）
        const auto wr = [&](const void* p, qint64 n) {
            if (file.write(reinterpret_cast<const char*>(p), n) != n)
                throw std::runtime_error("BIN写入文件失败：" + filePath.toStdString());
        };
        wr(magic, 8); wr(&ch, 4); wr(&rate, 8); wr(&first, 8);
        if (onFileOpened) onFileOpened(filePath);
        fileIndex = index;
        rows = 0;
    }

    void closeFile(QFile& file, const QString& filePath, long long rows) {
        if (!file.isOpen()) return;
        const bool flushed = file.flush();
        file.close();
        if (!flushed) throw std::runtime_error("BIN flush failed");
        if (onFileClosed) onFileClosed(filePath, rows);
    }

    double rate_;
    int channels_;
    QString directory_;
    std::string stamp_;
    std::deque<Block> queue_;
    std::mutex mutex_;
    std::condition_variable notFull_, notEmpty_, doneCv_;
    size_t queuedBytes_=0;
    std::thread worker_;
    bool completed_ = false, failed_ = false, done_ = false;
};
