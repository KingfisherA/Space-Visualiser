#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// Finding things by name: the solar system's bodies and the catalogues' landmarks, indexed once
// (their names lowercased) so each search only compares strings
namespace SV::UI
{
	struct SearchEntry
	{
		enum class Source
		{
			Body,    // A named body of the solar system (index into Application's namedBodies)
			Landmark // A landmark of the catalogues (index into Catalogue::landmarks)
		};
		Source source = Source::Body;
		size_t index = 0;
		std::string name;
		std::string kind;        // What it is ("Moon of Jupiter", "Galaxy", ...)
		std::string description; // Searched too (from three letters typed)
		float priority = 0.0f;   // Breaks ties between equally good matches (higher first)
	};

	class SearchIndex
	{
	public:
		void Clear();
		void Add(SearchEntry entry);
		[[nodiscard]] size_t GetSize() const { return entries.size(); }

		// The best matches for a query (ignoring case), best first: names that are the query, then
		// that start with it, then with a word starting with it, then that have it anywhere, then
		// kinds and descriptions that have it. The last query's results are kept, so asking again
		// for them costs nothing.
		const std::vector<const SearchEntry*>& Find(std::string_view query, size_t limit);

	private:
		struct Indexed
		{
			SearchEntry entry;
			std::string name;  // Lowercase
			std::string other; // The kind and description, lowercase
		};
		std::vector<Indexed> entries;

		std::string lastQuery;
		size_t lastLimit = 0;
		size_t lastSize = 0;
		std::vector<const SearchEntry*> results;
	};

	[[nodiscard]] std::string ToLower(std::string_view text);
}
