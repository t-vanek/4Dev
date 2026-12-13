#pragma once

#include <algorithm>
#include <cstring>
#include <map>
#include <vector>

// TMH and PND store unaligned little-endian records. Keep one allocation
// for the file and index offsets, so moving a unit cannot invalidate them.
namespace terrain
{
class Records
{
	std::vector<BYTE> bytes;
	size_t pos = 0;

protected:
	template<class T> T at(size_t offset) const
	{
		T result;
		std::memcpy(&result, bytes.data() + offset, sizeof(T));
		return result;
	}

	template<class T> bool take(T& result)
	{
		if (sizeof(T) > bytes.size() - pos)
			return false;
		result = at<T>(pos);
		pos += sizeof(T);
		return true;
	}

	template<class T> bool skip(DWORD count)
	{
		if (count > (bytes.size() - pos) / sizeof(T))
			return false;
		pos += count * sizeof(T);
		return true;
	}

	template<class T> void copy(size_t offset, DWORD count, std::vector<T>& out) const
	{
		out.resize(count);
		if (count)
			std::memcpy(out.data(), bytes.data() + offset, count * sizeof(T));
	}

public:
	bool read(CFile& file)
	{
		const auto length = file.GetLength();
		if (!length || length > MAXDWORD)
			return false;
		bytes.resize(size_t(length));
		return file.Read(bytes.data(), UINT(length)) == length;
	}

	size_t remaining() const { return bytes.size() - pos; }
	DWORD offset() const { return DWORD(pos); }
};

class Heights : public Records
{
	struct Cell { DWORD key, offset; };
	std::vector<Cell> cells;

public:
	bool parse(WORD unit)
	{
		// Current maps prefix the cell count with the unit ID. Older
		// files start directly with the DWORD count (no trailing pad).
		const bool tagged = remaining() >= sizeof(WORD) && at<WORD>(0) == unit;
		if (tagged && !skip<WORD>(1))
			return false;
		DWORD count;
		if (!take(count) || count > remaining() / (2 * sizeof(DWORD)))
			return false;
		cells.reserve(count);
		for (DWORD i = 0; i < count; ++i)
		{
			DWORD key, objects;
			if (!take(key))
				return false;
			const DWORD first = offset();
			if (!take(objects) || !skip<DWORD>(objects))
				return false;
			cells.push_back({key, first});
		}
		if (remaining() && (!tagged || remaining() != sizeof(WORD)))
			return false;
		auto less = [](Cell a, Cell b) { return a.key < b.key; };
		if (!std::is_sorted(cells.begin(), cells.end(), less))
			std::stable_sort(cells.begin(), cells.end(), less);
		return true;
	}

	bool empty() const { return cells.empty(); }

	struct Objects
	{
		const Heights& owner;
		DWORD offset, count;
		DWORD operator[](DWORD i) const { return owner.at<DWORD>(offset + (i + 1) * sizeof(DWORD)); }
	};

	Objects find(DWORD key) const
	{
		auto it = std::lower_bound(cells.begin(), cells.end(), key,
			[](Cell cell, DWORD value) { return cell.key < value; });
		if (it == cells.end() || it->key != key)
			return {*this, 0, 0};
		return {*this, it->offset, at<DWORD>(it->offset)};
	}
};

class Paths : public Records
{
public:
	struct Route { WORD target; DWORD offset; };
	using Row = std::vector<Route>;
	std::map<WORD, Row> rows;

	bool parse(MAPT2DPOINT& points, VECTORDWORD& blocks)
	{
		DWORD count;
		if (!take(count))
			return false;
		for (DWORD i = 0; i < count; ++i)
		{
			WORD id;
			T2DPOINT point;
			if (!take(id) || !take(point))
				return false;
			points.emplace(id, point);
		}
		DWORD blockCount;
		if (!take(blockCount))
			return false;
		const DWORD first = offset();
		if (!skip<DWORD>(blockCount) || !take(count))
			return false;
		copy(first, blockCount, blocks);
		for (DWORD i = 0; i < count; ++i)
		{
			WORD source;
			DWORD targets;
			if (!take(source) || !take(targets) || targets > remaining() / (sizeof(WORD) + sizeof(FLOAT) + sizeof(DWORD)))
				return false;
			if (!targets)
				continue;
			Row row;
			row.reserve(targets);
			for (DWORD j = 0; j < targets; ++j)
			{
				WORD target;
				DWORD nodes;
				if (!take(target))
					return false;
				row.push_back({target, offset()});
				if (!skip<FLOAT>(1) || !take(nodes) || !skip<WORD>(nodes))
					return false;
			}
			auto less = [](Route a, Route b) { return a.target < b.target; };
			if (!std::is_sorted(row.begin(), row.end(), less))
				std::stable_sort(row.begin(), row.end(), less);
			rows.emplace(source, std::move(row));
		}
		return true;
	}

	void decode(const Route& route, TPATHINFO& path) const
	{
		path.m_fDIST = at<FLOAT>(route.offset);
		const size_t pos = route.offset + sizeof(FLOAT);
		copy(pos + sizeof(DWORD), at<DWORD>(pos), path.m_vTPATH);
	}
};
}
