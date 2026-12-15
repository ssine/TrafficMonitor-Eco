#pragma once
#include <vector>
#include <algorithm>
#include <cstddef>

// Owned only by the acquisition thread. A failed GetIfTable call can change
// the required size, but that size must never be mistaken for the allocation.
class InterfaceTable
{
public:
    using Query = DWORD (WINAPI*)(PMIB_IFTABLE, PULONG, BOOL);

    MIB_IFTABLE* Read(Query query = ::GetIfTable)
    {
        for (int attempt = 0; attempt < 4; ++attempt)
        {
            ULONG bytes = static_cast<ULONG>(m_storage.size() * sizeof(DWORD));
            auto* table = reinterpret_cast<MIB_IFTABLE*>(m_storage.data());
            const DWORD status = query(table, &bytes, FALSE);
            if (status == ERROR_INSUFFICIENT_BUFFER)
            {
                if (bytes < sizeof(MIB_IFTABLE) || bytes > MAXDWORD - sizeof(DWORD))
                    return nullptr;
                m_storage.resize((bytes + sizeof(DWORD) - 1) / sizeof(DWORD));
                continue;
            }
            if (status != NO_ERROR || table->dwNumEntries == 0 ||
                table->dwNumEntries > (m_storage.size() * sizeof(DWORD) -
                    offsetof(MIB_IFTABLE, table)) / sizeof(MIB_IFROW))
                return nullptr;
            for (DWORD i = 0; i < table->dwNumEntries; ++i)
            {
                auto& row = table->table[i];
                // The adapter matching code consumes bDescr as a C string.
                row.bDescr[(std::min)(row.dwDescrLen, DWORD(MAXLEN_IFDESCR - 1))] = 0;
            }
            return table;
        }
        return nullptr;
    }

private:
    std::vector<DWORD> m_storage = std::vector<DWORD>(sizeof(MIB_IFTABLE) / sizeof(DWORD));
};
