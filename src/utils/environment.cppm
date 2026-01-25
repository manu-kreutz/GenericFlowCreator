module;

// std headers
#include <string>
#include <cstdlib>

// modules
export module utils:environment;


namespace gfc::utils {


export std::string getEnvVariableValue(const std::string& name, const std::string& default_value = "") noexcept
{
    const char * const env_value = std::getenv(name.c_str());

    if (nullptr == env_value)
    {
        return default_value;
    }

    return {env_value};
}


export bool setEnvVariableValue(const std::string& name, const std::string& value, bool overwrite = true) noexcept
{
#ifdef _WIN32
    const int result = _putenv_s(name.c_str(), value.c_str());
#else
    const int result = setenv(name.c_str(), value.c_str(), overwrite ? 1 : 0);
#endif

    if (0 != result)
    {
        return false;
    }

    return true;
}


} // namespace gfc::utils
