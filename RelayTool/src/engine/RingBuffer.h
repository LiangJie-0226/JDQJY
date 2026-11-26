#pragma once

#include <QVector>

#include <algorithm>

/** @file engine/RingBuffer.h —— 有界滚动缓冲（无 UI，可单测）。
 *
 * 语义：append 尾插；dropFront(n) 逻辑头部丢弃（惰性推进 head_，超阈值物理压缩）；
 * at(i)/first()/last()/begin()/end() 按逻辑下标访问，range-for 可直接用。
 * 与 QVector 头部 remove(0,n) 相比避免了整段 memmove 的滚动开销（paint 热路径）。 */

template <typename T>
class RingBuffer {
public:
    void append(const T& v) { buf_.append(v); }

    void append(T&& v) { buf_.append(std::move(v)); }

    /// 逻辑头部丢弃 n 个（n 自动截断到 size()）
    void dropFront(int n) {
        if (n <= 0) return;
        if (n >= size()) { clear(); return; }
        head_ += n;
        if (head_ > kCompactThreshold) { // 物理压缩：摊还 O(1)
            buf_.erase(buf_.begin(), buf_.begin() + head_);
            head_ = 0;
        }
    }

    void clear() { buf_.clear(); head_ = 0; }

    int size() const { return buf_.size() - head_; }
    bool isEmpty() const { return size() == 0; }

    const T& at(int i) const { return buf_.constData()[head_ + i]; }
    const T& operator[](int i) const { return at(i); }
    const T& first() const { return at(0); }
    const T& last() const { return at(size() - 1); }

    /// 供需要 QVector 的接口（导出/FFT快照等）线性拷贝
    QVector<T> toVector() const { return QVector<T>(buf_.constBegin() + head_, buf_.constEnd()); }

    class const_iterator {
    public:
        const T& operator*() const { return (*buf)[pos]; }
        const_iterator& operator++() { ++pos; return *this; }
        bool operator!=(const const_iterator& o) const { return pos != o.pos; }
    private:
        friend class RingBuffer;
        const_iterator(const QVector<T>* b, int p) : buf(b), pos(p) {}
        const QVector<T>* buf;
        int pos;
    };
    const_iterator begin() const { return const_iterator(&buf_, head_); }
    const_iterator end() const { return const_iterator(&buf_, buf_.size()); }

private:
    static constexpr int kCompactThreshold = 4096;
    QVector<T> buf_;
    int head_ = 0;
};
