#include "SV/UI/Search.hpp"

#include <algorithm>
#include <cctype>

namespace SV::UI
{
	std::string ToLower(const std::string_view text)
	{
		std::string lower(text);
		std::transform(lower.begin(), lower.end(), lower.begin(),
		               [](const unsigned char c) { return (char)std::tolower(c); });
		return lower;
	}

	namespace
	{
		// Whether a word of the text starts at a position (after a space, bracket, dash, ...)
		bool StartsWord(const std::string& text, const size_t position)
		{
			if (position == 0)
				return true;
			const unsigned char before = (unsigned char)text[position - 1];
			return !std::isalnum(before) && before < 0x80;
		}

		// How well a name matches (0 for not at all)
		int Score(const std::string& name, const std::string& other, const std::string& query)
		{
			if (name == query)
				return 5;
			size_t found = name.find(query);
			if (found == 0)
				return 4;
			while (found != std::string::npos) {
				if (StartsWord(name, found))
					return 3;
				found = name.find(query, found + 1);
			}
			if (name.find(query) != std::string::npos)
				return 2;
			if (query.size() >= 3 && other.find(query) != std::string::npos)
				return 1;
			return 0;
		}
	}

	void SearchIndex::Clear()
	{
		entries.clear();
		lastQuery.clear();
		results.clear();
	}

	void SearchIndex::Add(SearchEntry entry)
	{
		Indexed indexed;
		indexed.name = ToLower(entry.name);
		indexed.other = ToLower(entry.kind + " " + entry.description);
		indexed.entry = std::move(entry);
		entries.push_back(std::move(indexed));
	}

	const std::vector<const SearchEntry*>& SearchIndex::Find(const std::string_view query, const size_t limit)
	{
		std::string needle = ToLower(query);
		// (Without the spaces around it)
		const size_t first = needle.find_first_not_of(' ');
		const size_t last = needle.find_last_not_of(' ');
		needle = first == std::string::npos ? std::string() : needle.substr(first, last - first + 1);
		if (needle == lastQuery && limit == lastLimit && entries.size() == lastSize)
			return results;
		lastQuery = needle;
		lastLimit = limit;
		lastSize = entries.size();
		results.clear();
		if (needle.empty())
			return results;

		std::vector<std::pair<int, const Indexed*>> matches;
		for (const Indexed& indexed : entries) {
			if (const int score = Score(indexed.name, indexed.other, needle); score > 0)
				matches.emplace_back(score, &indexed);
		}
		const auto Better = [](const std::pair<int, const Indexed*>& a, const std::pair<int, const Indexed*>& b) {
			if (a.first != b.first)
				return a.first > b.first;
			if (a.second->entry.priority != b.second->entry.priority)
				return a.second->entry.priority > b.second->entry.priority;
			// Shorter names first (the better known, more often)
			return a.second->name.size() < b.second->name.size();
		};
		const size_t count = std::min(limit, matches.size());
		std::partial_sort(matches.begin(), matches.begin() + (std::ptrdiff_t)count, matches.end(), Better);
		for (size_t i = 0; i < count; i++)
			results.push_back(&matches[i].second->entry);
		return results;
	}
}
