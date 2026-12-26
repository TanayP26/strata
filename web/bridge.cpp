#include "strata/model.hpp"
#include <memory>
#include <sstream>
#include <iomanip>
using namespace strata;

namespace {
std::unique_ptr<Book> book;
std::string buffer;
Id next_id;
const char *send(std::ostringstream &out) {
    buffer = out.str();
    return buffer.c_str();
}
}

// op: 0 reset, 1 limit, 2 market, 3 cancel, 4 amend. TIF: GTC, IOC, FOK.
extern "C" const char *command(int op, int side, int price, int qty, int tif, int id) {
    try {
        std::vector<Trade> tape;
        Result r;
        Side s = side ? Side::sell : Side::buy;
        if (op == 0) {
            book = std::make_unique<Book>();
            next_id = 1;
            for (int level = 0; level < 6; ++level)
                for (auto dir : {Side::buy,Side::sell})
                    for (int k = 0; k < 3; ++k)
                        book->submit({next_id++,dir,dir==Side::buy?10000-level:10001+level,
                            Qty(5+(level*17+k*11+(dir==Side::sell?8:0))%33)},Tif::gtc,tape);
        } else {
            if (!book || op<1 || op>4 || tif<0 || tif>2 || side<0 || side>1 ||
                ((op==1 || op==4) && (price<1 || price>9999999)) ||
                (op!=3 && (qty<1 || qty>1000000))) return R"({"error":"Invalid order parameters"})";
            if (op==3) {
                if (!book->cancel(id)) return R"({"error":"Order no longer open"})";
            } else if (op==4) r=book->amend(id,price,qty,tape);
            else {
                id=next_id++;
                r=op==2 ? book->market(id,s,qty,tape) :
                    book->submit({Id(id),s,price,Qty(qty)},static_cast<Tif>(tif),tape);
            }
        }
        std::ostringstream out;
        out<<"{\"id\":"<<id<<",\"filled\":"<<r.filled<<",\"resting\":"<<r.resting
           <<",\"expired\":"<<r.expired<<",\"trades\":[";
        bool sep=false;
        for(auto t:tape) {
            if(sep) out<<',';
            sep=true;
            out<<'['<<t.maker<<','<<t.taker<<','<<t.price<<','<<t.qty<<']';
        }
        out<<"],\"orders\":[";
        sep=false;
        for(auto o:book->snapshot()) {
            if(sep) out<<',';
            sep=true;
            out<<'['<<o.id<<','<<(o.side==Side::sell)<<','<<o.price<<','<<o.qty<<']';
        }
        out<<"]}";
        return send(out);
    } catch(const std::exception &) {return R"({"error":"Order rejected. Check the open queue."})";}
}

extern "C" const char *study(int ahead,int regime,int ms,int hit,int join,int seed) {
    try {
        if(ahead<0 || ahead>8 || regime<0 || regime>1 || ms<250 || ms>2000 ||
           hit<1 || hit>20 || join<0 || join>12) return R"({"error":"Inputs outside model bounds"})";
        Model m;
        m.horizon=ms/1000.;
        m.rates[regime].hit_bid=hit;
        m.rates[regime].join_ask=join;
        std::ostringstream out;
        out<<std::setprecision(16)<<"{\"caps\":[";
        for(int cap:{5,6,8,10,12,16,24,32,64}) {
            m.cap=cap;
            if(cap!=5) out<<',';
            out<<'['<<cap<<','<<solve(m).at(ahead,5,regime).fill<<']';
        }
        m.cap=16;
        auto prob=solve(m).at(ahead,5,regime);
        auto sim=simulate(m,ahead,5,regime,10000,seed);
        out<<"],\"exact\":["<<prob.fill<<','<<prob.ask_gone<<','<<prob.timeout
           <<"],\"counts\":["<<sim.fills<<','<<sim.gone<<','<<sim.expired<<"]}";
        return send(out);
    } catch(const std::exception &) {return R"({"error":"Model failed to converge"})";}
}
