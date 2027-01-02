#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace dve::player {

// GPU light-grid layout. One word per 8^3 brick, followed by 4^3 child
// payloads in z/y/x order. Occupied headers store an 8-bit child mask and
// a 24-bit base payload index. Empty headers store a safe aligned skip size.
// CPU voxel storage and generation tracking stay independent of this layout.
inline std::vector<std::uint8_t> sparse_grid_bytes(
        std::span<const std::uint8_t> cells, std::array<std::uint32_t,3> dims,
        std::span<const std::uint8_t> childMasks = {}) {
    const auto [w,h,d] = dims;
    if (!w || !h || !d || cells.size() > (1ULL << 30) ||
        w > cells.size() || std::size_t(w)*h > cells.size() ||
        std::size_t(w)*h*d != cells.size()) return {};
    const auto nx=(w+7)/8, ny=(h+7)/8, nz=(d+7)/8;
    const std::size_t count = std::size_t(nx)*ny*nz;
    // Prefer the dense layout when headers + payload would not save space.
    if (count*4 >= cells.size() || (!childMasks.empty() && childMasks.size()!=count)) return {};
    std::vector<std::uint32_t> table(count,8);
    std::vector<std::uint8_t> bytes(count*4);
    const auto index = [=](unsigned x,unsigned y,unsigned z) {
        return (std::size_t(z)*ny + y)*nx + x;
    };
    for (unsigned bz=0; bz<nz; ++bz)
        for (unsigned by=0; by<ny; ++by)
            for (unsigned bx=0; bx<nx; ++bx) {
                const auto hints=childMasks.empty() ? 255U : childMasks[index(bx,by,bz)];
                if (!hints) continue;
                const auto base = static_cast<std::uint32_t>((bytes.size()-4*count)/64);
                std::uint32_t mask=0;
                for (unsigned child=0; child<8; ++child) {
                    if (!(hints & (1U<<child))) continue;
                    const auto x=bx*8+(child&1)*4, y=by*8+((child>>1)&1)*4, z=bz*8+(child>>2)*4;
                    if (x>=w || y>=h || z>=d) continue;
                    std::array<std::uint32_t,16> rows{};
                    std::uint32_t any=0;
                    const auto cols=std::min(4U,w-x);
                    for (unsigned k=0; k<4 && k+z<d; ++k) {
                        const auto start=(std::size_t(k+z)*h + y)*w + x;
                        for (unsigned j=0; j<4 && j+y<h; ++j) {
                            auto& row=rows[k*4+j];
                            std::memcpy(&row,cells.data()+start+j*w,cols);
                            any |= row;
                        }
                    }
                    if (!any) continue;
                    if (bytes.size()+64 >= cells.size()) return {};
                    mask |= 1U<<child;
                    const auto* data=reinterpret_cast<const std::uint8_t*>(rows.data());
                    bytes.insert(bytes.end(),data,data+64);
                }
                if (mask) table[index(bx,by,bz)]=(mask<<24)|base;
            }
    // Collapse empty siblings bottom-up. Propagating the empty parent's
    // extent into its leaves makes each GPU jump a single table lookup.
    for (unsigned side=2; side<=32 && side/2<std::max({nx,ny,nz}); side*=2) {
        for (unsigned z=0; z<nz; z+=side)
            for (unsigned y=0; y<ny; y+=side)
                for (unsigned x=0; x<nx; x+=side) {
                    const auto endX=std::min(x+side,nx), endY=std::min(y+side,ny), endZ=std::min(z+side,nz);
                    bool empty=true;
                    for (unsigned k=z; k<endZ && empty; k+=side/2)
                        for (unsigned j=y; j<endY && empty; j+=side/2)
                            for (unsigned i=x; i<endX; i+=side/2)
                                empty &= table[index(i,j,k)] == side*4;
                    if (!empty) continue;
                    for (unsigned k=z; k<endZ; ++k)
                        for (unsigned j=y; j<endY; ++j)
                            std::fill_n(table.data()+index(x,j,k),endX-x,side*8);
                }
    }
    std::memcpy(bytes.data(),table.data(),count*4);
    return bytes;
}
} // namespace dve::player
