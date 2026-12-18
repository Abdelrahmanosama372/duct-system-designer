#include "autocad/database/NodNetworkRepository.h"
#include "PersistenceDatabase.h"
#include "dbdict.h"
#include "dbpl.h"
#include "dbxrecrd.h"
#include <algorithm>
#include <charconv>
#include <cwchar>
#include <limits>
#include <set>

namespace Autocad::Persistence {
using namespace detail;
using namespace dsd::application::persistence;

namespace {
struct Release {
    void operator()(resbuf *value) const {
        if (value)
            acutRelRb(value);
    }
};

std::string read_record(AcDbObjectId id) {
    auto record = open<AcDbXrecord>(id);
    resbuf *raw = nullptr;
    check(record->rbChain(&raw), "Could not read NOD record");
    std::unique_ptr<resbuf, Release> chain(raw);
    std::string bytes;
    int high = -1;
    for (auto *item = raw; item; item = item->rbnext) {
        if (item->restype != 1 || !item->resval.rstring || std::wcslen(item->resval.rstring) > 240)
            throw std::invalid_argument("Invalid NOD payload chunk");
        for (const auto *p = item->resval.rstring; *p; ++p) {
            const int n = *p >= L'0' && *p <= L'9' ? *p - L'0' : *p >= L'a' && *p <= L'f' ? *p - L'a' + 10 : -1;
            if (n < 0)
                throw std::invalid_argument("Invalid NOD payload encoding");
            if (high < 0)
                high = n;
            else {
                bytes.push_back(static_cast<char>((high << 4) | n));
                high = -1;
            }
        }
        if (bytes.size() > 64 * 1024 * 1024)
            throw std::invalid_argument("NOD record exceeds size limit");
    }
    if (high >= 0)
        throw std::invalid_argument("Truncated NOD payload");
    return bytes;
}

AcDbObjectId dictionary(AcDbDatabase &db, AcDbObjectId parent, const wchar_t *name) {
    auto *owner = get<AcDbDictionary>(db, parent, AcDb::kForWrite);
    AcDbObjectId id;
    if (owner->has(name)) {
        check(owner->getAt(name, id), "Could not find NOD dictionary");
        return id;
    }
    auto value = std::make_unique<AcDbDictionary>();
    check(owner->setAt(name, value.get(), id), "Could not create NOD dictionary");
    adopted(db, value.release());
    return id;
}

void write_record(AcDbDatabase &db, AcDbObjectId parent, const wchar_t *name, const std::string &bytes) {
    auto *owner = get<AcDbDictionary>(db, parent, AcDb::kForWrite);
    AcDbObjectId id;
    AcDbXrecord *record = nullptr;
    if (owner->has(name)) {
        check(owner->getAt(name, id), "Could not find NOD record");
        record = get<AcDbXrecord>(db, id, AcDb::kForWrite);
    } else {
        auto value = std::make_unique<AcDbXrecord>();
        check(owner->setAt(name, value.get(), id), "Could not create NOD record");
        record = value.release();
        adopted(db, record);
    }
    std::unique_ptr<resbuf, Release> chain;
    resbuf *last = nullptr;
    std::wstring chunk;
    const auto append = [&]() {
        auto *item = acutNewRb(1);
        if (!item)
            throw std::bad_alloc{};
        item->resval.rstring = nullptr;
        const auto status = acutNewString(chunk.c_str(), item->resval.rstring);
        if (status != Acad::eOk || !item->resval.rstring) {
            acutRelRb(item);
            throw std::bad_alloc{};
        }
        if (last)
            last->rbnext = item;
        else
            chain.reset(item);
        last = item;
        chunk.clear();
    };
    constexpr wchar_t digits[] = L"0123456789abcdef";
    for (unsigned char c : bytes) {
        chunk += digits[c >> 4];
        chunk += digits[c & 15];
        if (chunk.size() == 240)
            append();
    }
    if (!chunk.empty())
        append();
    check(record->setFromRbChain(*chain), "Could not write NOD record");
}

// Store actual translated DWG object references alongside the portable header.
void write_level_refs(AcDbDatabase &db, AcDbObjectId root, const DrawingHeader &header) {
    const auto dictId = dictionary(db, root, L"LEVEL_AREAS");
    auto *dict = get<AcDbDictionary>(db, dictId, AcDb::kForWrite);
    std::set<std::wstring> retained;
    if (header.project)
        for (const auto &level : header.project->building_levels) {
            const auto key = wide(level.id);
            retained.insert(key);
            AcDbObjectId recordId;
            AcDbXrecord *record = nullptr;
            if (dict->has(key.c_str())) {
                check(dict->getAt(key.c_str(), recordId), "Could not find level area reference");
                record = get<AcDbXrecord>(db, recordId, AcDb::kForWrite);
            } else {
                auto value = std::make_unique<AcDbXrecord>();
                check(dict->setAt(key.c_str(), value.get(), recordId), "Could not create level area reference");
                record = value.release();
                adopted(db, record);
            }
            record->setXlateReferences(true);
            auto *raw = acutNewRb(1);
            if (!raw)
                throw std::bad_alloc{};
            raw->resval.rstring = nullptr;
            std::unique_ptr<resbuf, Release> chain(raw);
            check(acutNewString(key.c_str(), raw->resval.rstring), "Could not store level identifier");
            const auto boundary = resolve(db, level.boundary_handle);
            // Deleted sources remain represented by their saved handles; the network
            // is retained as inconsistent instead of preventing all NOD writes.
            if (!boundary.isNull()) {
                auto *reference = acutNewRb(330);
                if (!reference)
                    throw std::bad_alloc{};
                raw->rbnext = reference;
                check(acdbGetAdsName(reference->resval.rlname, boundary), "Could not reference level area boundary");
            }
            check(record->setFromRbChain(*raw), "Could not save level area reference");
        }
    std::vector<std::wstring> removed;
    std::unique_ptr<AcDbDictionaryIterator> iterator(dict->newIterator());
    for (; !iterator->done(); iterator->next())
        if (!retained.contains(iterator->name()))
            removed.emplace_back(iterator->name());
    for (const auto &key : removed) {
        AcDbObjectId id;
        check(dict->remove(key.c_str(), id), "Could not remove level reference");
        check(get<AcDbXrecord>(db, id, AcDb::kForWrite)->erase(), "Could not erase unused level reference");
    }
}

void read_level_refs(AcDbDatabase &db, AcDbDictionary &root, DrawingHeader &header) {
    if (!header.project)
        return;
    AcDbObjectId dictId;
    Object<AcDbDictionary> refs;
    if (root.has(L"LEVEL_AREAS")) {
        check(root.getAt(L"LEVEL_AREAS", dictId), "Could not read level area references");
        refs = open<AcDbDictionary>(dictId);
    }
    for (auto &level : header.project->building_levels) {
        auto id = resolve(db, level.boundary_handle);
        if (refs && refs->has(wide(level.id).c_str())) {
            AcDbObjectId recordId;
            check(refs->getAt(wide(level.id).c_str(), recordId), "Could not read level area reference");
            auto record = open<AcDbXrecord>(recordId);
            resbuf *raw = nullptr;
            check(record->rbChain(&raw), "Could not read level area pointer");
            std::unique_ptr<resbuf, Release> chain(raw);
            id = AcDbObjectId::kNull;
            for (auto *item = raw; item; item = item->rbnext)
                if (item->restype == 330) {
                    if (acdbGetObjectId(id, item->resval.rlname) != Acad::eOk)
                        id = AcDbObjectId::kNull;
                    break;
                }
        }
        level.boundary_handle.clear();
        if (!id.isNull() && id.isValid() && !id.isErased()) {
            auto entity = open<AcDbEntity>(id);
            const auto *poly = AcDbPolyline::cast(entity.get());
            double area = 0;
            if (poly && poly->isClosed() && poly->getArea(area) == Acad::eOk && std::abs(area) > 1e-10)
                level.boundary_handle = handle(*poly);
        }
    }
}

} // namespace

StoredDrawing NodNetworkRepository::Read(AcDbDatabase &database) const {
    StoredDrawing out;
    try {
        auto nod = open<AcDbDictionary>(database.namedObjectsDictionaryId());
        AcDbObjectId rootId;
        if (!nod->has(L"DSD"))
            return out;
        check(nod->getAt(L"DSD", rootId), "Could not read DSD dictionary");
        auto root = open<AcDbDictionary>(rootId);
        AcDbObjectId id;
        if (!root->has(L"HEADER"))
            throw std::invalid_argument("DSD persistence header is missing");
        check(root->getAt(L"HEADER", id), "Could not read drawing persistence header");
        out.header = NetworkRecordCodec::decode_header(read_record(id));
        read_level_refs(database, *root, out.header);
        if (!root->has(L"NETWORKS"))
            return out;
        check(root->getAt(L"NETWORKS", id), "Could not read network dictionary");
        auto networks = open<AcDbDictionary>(id);
        std::unique_ptr<AcDbDictionaryIterator> iterator(networks->newIterator());
        for (; !iterator->done(); iterator->next()) {
            // Reserve IDs even when their payload cannot be read. A new registration must
            // never overwrite an unreadable record that we promised to preserve.
            const auto key = narrow(iterator->name());
            if (key.starts_with("NET-")) {
                int number = 0;
                const auto [end, error] = std::from_chars(key.data() + 4, key.data() + key.size(), number);
                if (error == std::errc{} && end == key.data() + key.size() && number > 0 &&
                    number < (std::numeric_limits<int>::max)())
                    out.header.next_network_id = (std::max)(out.header.next_network_id, number + 1);
            }
            try {
                auto network = NetworkRecordCodec::decode_network(read_record(iterator->objectId()));
                if (wide(network.registered.network.id) != iterator->name())
                    throw std::invalid_argument("Network dictionary key does not match record ID");
                out.networks.push_back(std::move(network));
            } catch (const std::exception &error) {
                out.issues.push_back(narrow(iterator->name()) + ": " + error.what());
            }
        }
    } catch (const std::exception &error) {
        out.writable = false;
        out.issues.push_back(error.what());
    }
    return out;
}

void NodNetworkRepository::RemoveNetwork(AcDbDatabase &db, const std::string &network_id) const {
    auto *nod = get<AcDbDictionary>(db, db.namedObjectsDictionaryId());
    AcDbObjectId root_id, networks_id;
    if (!nod->has(L"DSD"))
        return;
    check(nod->getAt(L"DSD", root_id), "Could not find DSD dictionary");
    auto *root = get<AcDbDictionary>(db, root_id);
    if (!root->has(L"NETWORKS"))
        return;
    check(root->getAt(L"NETWORKS", networks_id), "Could not find network dictionary");
    auto *networks = get<AcDbDictionary>(db, networks_id, AcDb::kForWrite);
    const auto key = wide(network_id);
    if (!networks->has(key.c_str()))
        return;
    AcDbObjectId record_id;
    check(networks->remove(key.c_str(), record_id), "Could not remove network record");
    check(get<AcDbXrecord>(db, record_id, AcDb::kForWrite)->erase(), "Could not erase deleted network record");
}

void NodNetworkRepository::Write(AcDbDatabase &db, const DrawingHeader &header,
                                 const std::vector<NetworkRecord> &networks) const {
    const auto root = dictionary(db, db.namedObjectsDictionaryId(), L"DSD");
    write_level_refs(db, root, header);
    write_record(db, root, L"HEADER", NetworkRecordCodec::encode_header(header));
    const auto dict = dictionary(db, root, L"NETWORKS");
    for (const auto &network : networks)
        write_record(db, dict, wide(network.registered.network.id).c_str(),
                     NetworkRecordCodec::encode_network(network));
}
} // namespace Autocad::Persistence
