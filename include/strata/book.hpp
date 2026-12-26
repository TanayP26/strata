#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <limits>
#include <map>
#include <memory_resource>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace strata {
using Id = std::uint64_t;
using Price = std::int64_t;
using Qty = std::uint32_t;
enum class Side { buy, sell };
enum class Tif { gtc, ioc, fok };
struct Order {
    Id id;
    Side side;
    Price price;
    Qty qty;
    bool operator==(const Order &) const = default;
};
struct Trade {
    Id maker, taker;
    Price price;
    Qty qty;
    bool operator==(const Trade &) const = default;
};
struct Result {
    Qty filled = 0, resting = 0, expired = 0;
    bool operator==(const Result &) const = default;
};

// Single writer. References into the arena are never exposed to clients.
// One FIFO per tick. Slot zero is a permanent null link.
class Book {
    using Index = std::uint32_t;
    struct Node {
        Order o{};
        Index prev = 0, next = 0;
    };
    struct Level {
        Index head = 0, tail = 0;
        std::uint64_t total = 0;
    };
    using Ladder = std::pmr::map<Price, Level>;
    Ladder bids, asks;
    std::vector<Node> arena{Node{}};
    std::pmr::unordered_map<Id, Index> live;
    Index free_head = 0;
    Ladder &ladder(Side s) { return s == Side::buy ? bids : asks; }
    static bool crosses(const Order &o, Price p) {
        return o.side == Side::buy ? o.price >= p : o.price <= p;
    }
    bool enough(const Order &o) const {
        std::uint64_t left = o.qty;
        auto scan = [&](auto first, auto last) {
            for (; first != last && crosses(o, first->first); ++first) {
                if (first->second.total >= left)
                    return true;
                left -= first->second.total;
            }
            return false;
        };
        return o.side == Side::buy ? scan(asks.begin(), asks.end())
                                   : scan(bids.rbegin(), bids.rend());
    }
    void append(Order o) {
        Index i = free_head;
        if (i)
            free_head = arena[i].next;
        else {
            if (arena.size() >= std::numeric_limits<Index>::max())
                throw std::length_error("arena full");
            i = static_cast<Index>(arena.size());
            arena.emplace_back();
        }
        auto &l = ladder(o.side)[o.price];
        arena[i] = {o, l.tail, 0};
        if (l.tail)
            arena[l.tail].next = i;
        else
            l.head = i;
        l.tail = i;
        l.total += o.qty;
        live.emplace(o.id, i);
    }
    void unlink(Index i, Ladder &levels, Ladder::iterator it) {
        auto &n = arena[i];
        auto &l = it->second;
        l.total -= n.o.qty;
        if (n.prev)
            arena[n.prev].next = n.next;
        else
            l.head = n.next;
        if (n.next)
            arena[n.next].prev = n.prev;
        else
            l.tail = n.prev;
        live.erase(n.o.id);
        n.next = free_head;
        free_head = i;
        if (!l.head)
            levels.erase(it);
    }

  public:
    explicit Book(std::size_t reserve = 256,
                  std::pmr::memory_resource *resource = std::pmr::new_delete_resource())
        : bids(resource), asks(resource), live(resource) {
        arena.reserve(reserve + 1);
        live.reserve(reserve);
    }
    std::size_t size() const { return live.size(); }
    std::optional<Price> best(Side side) const {
        if (side == Side::buy) {
            if (!bids.empty())
                return bids.rbegin()->first;
        } else if (!asks.empty())
            return asks.begin()->first;
        return {};
    }
    bool cancel(Id id) {
        auto it = live.find(id);
        if (it == live.end())
            return false;
        auto i = it->second;
        auto o = arena[i].o;
        auto &levels = ladder(o.side);
        unlink(i, levels, levels.find(o.price));
        return true;
    }
    // Trades append to the caller's buffer. An empty FOK fill expires in full.
    Result submit(Order o, Tif tif, std::vector<Trade> &tape) {
        if (!o.id || o.price <= 0 || !o.qty || live.contains(o.id))
            throw std::invalid_argument("invalid order or duplicate live id");
        if (tif == Tif::fok && !enough(o))
            return {0, 0, o.qty};
        Qty initial = o.qty;
        bool buy = o.side == Side::buy;
        auto &opp = buy ? asks : bids;
        while (o.qty && !opp.empty()) {
            auto it = buy ? opp.begin() : std::prev(opp.end());
            if (!crosses(o, it->first))
                break;
            auto i = it->second.head;
            auto &maker = arena[i].o;
            Qty q = std::min(o.qty, maker.qty);
            tape.push_back({maker.id, o.id, maker.price, q});
            o.qty -= q;
            maker.qty -= q;
            it->second.total -= q;
            if (!maker.qty)
                unlink(i, opp, it);
        }
        if (tif == Tif::gtc && o.qty)
            append(o);
        return {initial - o.qty, tif == Tif::gtc ? o.qty : 0, tif != Tif::gtc ? o.qty : 0};
    }
    Result market(Id id, Side side, Qty q, std::vector<Trade> &tape) {
        return submit({id, side, side == Side::buy ? std::numeric_limits<Price>::max() : 1, q},
                      Tif::ioc, tape);
    }
    // An unchanged price cannot cross the spread in a resting book.
    // Increasing size loses FIFO priority but leaves the ID and slot live.
    Result amend(Id id, Price price, Qty qty, std::vector<Trade> &tape) {
        if (price <= 0 || !qty)
            throw std::invalid_argument("invalid amendment");
        const Index i = live.at(id);
        auto &node = arena[i];
        auto &o = node.o;
        if (o.price == price) {
            auto &level = ladder(o.side).at(price);
            if (qty > o.qty && i != level.tail) {
                // A non-tail node always has a successor, even at the head.
                if (node.prev)
                    arena[node.prev].next = node.next;
                else
                    level.head = node.next;
                arena[node.next].prev = node.prev;
                node.prev = level.tail;
                node.next = 0;
                arena[level.tail].next = i;
                level.tail = i;
            }
            level.total = level.total - o.qty + qty;
            o.qty = qty;
            return {0, qty, 0};
        }
        auto s = o.side;
        cancel(id);
        return submit({id, s, price, qty}, Tif::gtc, tape);
    }
    // Also validates queue links, aggregates, ID index and slot ownership.
    std::vector<Order> snapshot() const {
        std::vector<Order> out;
        std::vector<bool> seen(arena.size());
        auto check = [](bool ok) {
            if (!ok)
                throw std::logic_error("book invariant");
        };
        auto visit = [&](const auto &item, Side s) {
            auto &[p, l] = item;
            Index prev = 0;
            std::uint64_t total = 0;
            for (auto i = l.head; i; i = arena.at(i).next) {
                auto &n = arena.at(i);
                check(!seen[i] && n.prev == prev && n.o.price == p && n.o.side == s);
                check(live.at(n.o.id) == i && n.o.qty > 0);
                seen[i] = true;
                total += n.o.qty;
                out.push_back(n.o);
                prev = i;
            }
            check(prev && prev == l.tail && total == l.total);
        };
        for (auto i = bids.rbegin(); i != bids.rend(); ++i)
            visit(*i, Side::buy);
        for (auto &i : asks)
            visit(i, Side::sell);
        check(bids.empty() || asks.empty() || bids.rbegin()->first < asks.begin()->first);
        check(out.size() == live.size());
        for (Index i = free_head; i; i = arena.at(i).next) {
            check(!seen.at(i));
            seen[i] = true;
        }
        check(std::count(seen.begin(), seen.end(), true) + 1 == static_cast<long>(arena.size()));
        return out;
    }
};
} // namespace strata
