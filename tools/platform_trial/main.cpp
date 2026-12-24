import std;
import greeting;

/// @brief Uses the three features GFC depends on: contracts, modules and `import std;`.
/// @return 0 if everything works.
int main()
{
    std::println("{} from a module, C++ {}, contracts {}", repeat("hello ", 2), __cplusplus, __cpp_contracts);
    return 0;
}
