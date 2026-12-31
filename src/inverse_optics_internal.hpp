#pragma once
#include "dve/inverse_mask.hpp"
#include "dve/asset_cooker.hpp"
#include <iosfwd>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <vector>

namespace dve::optics {
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;
using Grid = std::vector<double>;
using Progress = std::function<bool(float)>;
void tick(const Progress&,float);
void png(const fs::path&,unsigned,const Grid&);
void meshFile(const fs::path&,ImportedMesh,bool,std::vector<ImportedMaterial> palette={});
void quad(ImportedMesh&,unsigned,unsigned,unsigned,unsigned);
void stl(const fs::path&,const ImportedMesh&);
void viewer(std::ostream&,const ImportedMesh&,double,bool);
ImportedMesh shell(const Bytes&,unsigned,float,const Progress&);
ImportedMesh plate(const Grid& mm,unsigned n,float width,const char* name);
void lantern(const Grid&,const InverseMaskSettings&,InverseMaskResult&,std::ostream&,const Progress&);
void engrave(const Grid&,const InverseMaskSettings&,InverseMaskResult&,std::ostream&,const Progress&);
}
