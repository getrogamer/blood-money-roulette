#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "inventory_availability.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>

using namespace roulette_native;
static unsigned checks = 0;
static void Check(bool value, const char* message) {
    ++checks;
    if (!value) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
static InventoryAvailability Items(std::initializer_list<int> types) {
    auto cursor = types.begin();
    return CollectInventory([&]() -> InventoryStep {
        return cursor == types.end() ? InventoryStep{InventoryStepKind::End, -1}
            : InventoryStep{InventoryStepKind::Item, *cursor++};
    });
}
int main(int argc, char** argv) {
    auto empty = Items({});
    Check(empty.known && empty.inspected == 0 && !empty.Has(2), "valid empty inventory");
    auto standard = Items({38,54,8,-1,54});
    Check(standard.known && standard.Has(38) && standard.Has(54) && standard.Has(8), "standard gear recognized");
    Check(!standard.Has(2) && !standard.Has(3), "unselected Silverballer is not inferred");
    Check(standard.inspected == 5 && standard.itemTypes.size() == 3, "duplicates and unrelated items handled");
    Check(Items({2}).Has(2) && !Items({2}).Has(3), "raw type IDs preserved");
    Check(Items({3}).Has(3), "pickup Silverballer variant retained");
    unsigned calls = 0;
    auto invalid = CollectInventory([&]() -> InventoryStep {
        return ++calls == 1 ? InventoryStep{InventoryStepKind::Item,2}
                            : InventoryStep{InventoryStepKind::Invalid,-1};
    });
    Check(!invalid.known && !invalid.Has(2) && calls == 2, "partial invalid enumeration fails closed");
    calls = 0;
    auto cycle = CollectInventory([&]() -> InventoryStep {
        ++calls; return {InventoryStepKind::Item,2};
    });
    Check(!cycle.known && !cycle.Has(2) && calls == InventoryEntryLimit + 1, "iterator cycle is bounded");
    calls = 0;
    auto exact = CollectInventory([&]() -> InventoryStep {
        return calls++ < InventoryEntryLimit ? InventoryStep{InventoryStepKind::Item,38}
                                            : InventoryStep{InventoryStepKind::End,-1};
    });
    Check(exact.known && exact.inspected == InventoryEntryLimit && exact.Has(38), "exact capacity is valid");
    Check(!ReadPlayerInventory(0, static_cast<void* (__cdecl*)(std::uint32_t)>(nullptr)).known, "null inputs rejected without native calls");
    if (argc == 2) {
        std::ifstream stream(argv[1], std::ios::binary);
        std::vector<char> dump((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        const std::size_t offset = InventoryCountAddress - 0x400000u;
        Check(dump.size() >= offset + sizeof(InventoryCountSignature), "mapped dump available");
        Check(std::memcmp(dump.data()+offset,InventoryCountSignature,sizeof(InventoryCountSignature)) == 0,
              "inventory ABI signature matches the user's mapped Steam executable");
    }
    std::cout << checks << " inventory checks passed\n";
}
