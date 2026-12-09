#pragma once
#include <QVector>
#include <QtGlobal>

#include <algorithm>

/// Кольцевой буфер фиксированной ёмкости: при переполнении вытесняет самую
/// старую запись. Не потокобезопасен — синхронизацию обеспечивает владелец.
template <class T>
class CircularBuffer {
public:
	explicit CircularBuffer(int capacity = 0)
		: buffer(std::max(capacity, 0)) {
	}

	void push(const T& value) {
		if (buffer.isEmpty()) {
			return;
		}

		buffer[head] = value;
		head = (head + 1) % buffer.size();
		if (count < buffer.size()) {
			count++;
		}
	}

	/// Копия содержимого в порядке поступления: от самой старой записи к новой.
	QVector<T> toVector() const {
		QVector<T> result;
		result.reserve(count);

		if (count < buffer.size()) {
			for (int index = 0; index < count; index++) {
				result.append(buffer.at(index));
			}
			return result;
		}

		for (int index = 0; index < buffer.size(); index++) {
			result.append(buffer.at((head + index) % buffer.size()));
		}
		return result;
	}

	void clear() {
		head = 0;
		count = 0;
	}

	int size() const {
		return count;
	}

	int capacity() const {
		return buffer.size();
	}

	bool isEmpty() const {
		return count == 0;
	}

private:
	QVector<T> buffer;
	int head = 0;
	int count = 0;
};
