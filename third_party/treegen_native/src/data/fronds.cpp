// From `fronds` in plants/fronds.js. Written by tools/tables.mjs.
#include "table.hpp"

namespace treegen::tables {

static const char* const rows[] = {
    "Oenocarpus bataua\tlow=-0.36\thigh=1.42\tarch=0.143\tstart=0.14\tpitch=-0.18\tscatter=0.147\tstalk=0.183",
    "Peach Palm\tlow=-0.92\thigh=1.31\tarch=0.252\tstart=0.123\tpitch=-0.473\tscatter=0.629\tstalk=0.146",
    "Walking Palm\tlow=-0.554\thigh=1.341\tarch=0.183\tstart=0.131\tpitch=-0.275\tscatter=0.475\tstalk=0.177",
    "Heart of Palm\tlow=-0.598\thigh=1.327\tarch=0.223\tstart=0.134\tpitch=-0.322\tscatter=0.193\tstalk=0.157",
    "Queen Palm\tlow=-0.964\thigh=1.31\tarch=0.266\tstart=0.091\tpitch=-0.427\tscatter=0.612\tstalk=0.176",
    "Geonoma schottiana\tlow=-0.323\thigh=1.262\tarch=0.218\tstart=0.176\tpitch=-0.282\tscatter=0.252\tstalk=0.094",
    "Licuri Palm\tlow=-0.722\thigh=1.366\tarch=0.254\tstart=0.107\tpitch=-0.119\tscatter=0.427\tstalk=0.182",
    "Jelly Palm\tlow=-1.16\thigh=1.287\tarch=0.311\tstart=0.106\tpitch=0.247\tscatter=0.186\tstalk=0.16",
    "Madagascar Cycad\tlow=-0.62\thigh=1.29\tarch=0.163\tstart=0.111\tpitch=0.071\tscatter=0.083\tstalk=0.123",
    "Golden Cane Palm\tlow=-0.68\thigh=1.39\tarch=0.281\tstart=0.154\tpitch=0.086\tscatter=0.227\tstalk=0.157\tcanes=5",
    "Chrysalidocarpus decipiens\tlow=-0.729\thigh=1.28\tarch=0.254\tstart=0.087\tpitch=0.287\tscatter=0.14\tstalk=0.128",
    "Madagascar Cane Palm\tlow=-0.561\thigh=1.13\tarch=0.196\tstart=0.176\tpitch=0.096\tscatter=0.724\tstalk=0.161\tcanes=2",
    "Baron\342\200\231s Palm\tlow=-0.81\thigh=1.18\tarch=0.224\tstart=0.129\tpitch=0.14\tscatter=0.256\tstalk=0.155\tcanes=4",
    "High Plateau Coconut\tlow=-0.812\thigh=1.36\tarch=0.25\tstart=0.106\tpitch=-0.128\tscatter=0.131\tstalk=0.142",
    "Madagascar Window Palm\tlow=-0.839\thigh=1.458\tarch=0.293\tstart=0.09\tpitch=-0.218\tscatter=0.186\tstalk=0.184",
    "Majesty Palm\tlow=-0.567\thigh=1.318\tarch=0.274\tstart=0.14\tpitch=-0.069\tscatter=0.124\tstalk=0.143",
    "Ravenea xerophila\tlow=-0.08\thigh=1.349\tarch=0.125\tstart=0.2\tpitch=0.305\tscatter=0.275\tstalk=0.147",
    "Ecuador Ivory Palm\tlow=-0.317\thigh=1.36\tarch=0.237\tstart=0.126\tpitch=0.015\tscatter=0.077\tstalk=0.116",
    "Solitary A\303\247a\303\255 Palm\tlow=-0.593\thigh=1.16\tarch=0.285\tstart=0.095\tpitch=0.497\tscatter=0.117\tstalk=0.149",
    "Iriartea deltoidea\tlow=-0.658\thigh=1.228\tarch=0.267\tstart=0.14\tpitch=0.231\tscatter=0.361\tstalk=0.123",
    "Attalea colenda\tlow=-0.59\thigh=1.426\tarch=0.297\tstart=0.106\tpitch=0.223\tscatter=0.212\tstalk=0.158",
    "Geonoma undata\tlow=-0.537\thigh=1.164\tarch=0.181\tstart=0.213\tpitch=0.302\tscatter=0.334\tstalk=0.211",
    "Bactris major\tlow=-0.28\thigh=1.389\tarch=0.19\tstart=0.106\tpitch=0.148\tscatter=0.218\tstalk=0.142\tcanes=6",
    "Attalea butyracea\tlow=-0.789\thigh=1.464\tarch=0.336\tstart=0.078\tpitch=0.184\tscatter=0.18\tstalk=0.115",
    "Ceroxylon vogelianum\tlow=-0.754\thigh=1.174\tarch=0.246\tstart=0.146\tpitch=0.211\tscatter=0.113\tstalk=0.173",
    "Coconut Palm\tlow=-0.91\thigh=1.29\tarch=0.25\tstart=0.116\tpitch=-0.54\tscatter=0.19\tstalk=0.243",
    "Canary Island Date Palm\tlow=-1.075\thigh=1.36\tarch=0.255\tstart=0.087\tpitch=0.27\tscatter=0.32\tstalk=0.157",
    "Date Palm\tlow=-0.79\thigh=1.19\tarch=0.17\tstart=0.126\tpitch=0.35\tscatter=0.36\tstalk=0.179",
    "Cuban Royal Palm\tlow=-0.79\thigh=1.16\tarch=0.186\tstart=0.064\tpitch=-0.14\tscatter=0.86\tstalk=0.19",
    "Chilean Wine Palm\tlow=-0.99\thigh=1.39\tarch=0.205\tstart=0.109\tpitch=0.12\tscatter=0.14\tstalk=0.133",
    "Tasmanian Tree Fern\tlow=-0.375\thigh=1.22\tarch=0.21\tstart=0.153\tpitch=-0.09\tscatter=0.11\tstalk=0.119",
    "Silver Tree Fern\tlow=-0.53\thigh=0.87\tarch=0.201\tstart=0.203\tpitch=0.03\tscatter=0.082\tstalk=0.103",
};

static const Table& whole() {
  static const Table table(rows);
  return table;
}

const Row& fronds(std::string_view name) { return whole()[name]; }

}  // namespace treegen::tables
