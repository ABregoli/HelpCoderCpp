// Collega Vulkan quando serve, invece che all'avvio del programma: vulkan-1.dll arriva con il driver della scheda grafica
// e su alcuni computer manca. llama.cpp prende da qui tutte le funzioni di Vulkan.
#include <vulkan/vulkan_core.h>

#include <cstdint>
#include <cstring>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace {
using Symbol = void (*)();
/// Funzione esportata dal driver, nullptr se il driver manca.
Symbol find(const char* name) {
#ifdef _WIN32
    // Solo dalla cartella di sistema: una DLL con lo stesso nome altrove non viene mai caricata.
    static const auto library = LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return library ? reinterpret_cast<Symbol>(GetProcAddress(library, name)) : nullptr;
#else
    static void* const library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    return library ? reinterpret_cast<Symbol>(dlsym(library, name)) : nullptr;
#endif
}
VKAPI_ATTR VkResult VKAPI_CALL noDriver(uint32_t*) { return VK_ERROR_INCOMPATIBLE_DRIVER; }
} // namespace

extern "C" {
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance instance, const char* name) {
    static const auto driver = reinterpret_cast<PFN_vkGetInstanceProcAddr>(find("vkGetInstanceProcAddr"));
    if (driver) return driver(instance, name);
    // È la prima funzione che llama.cpp chiama: con questo errore rinuncia a Vulkan e prosegue.
    return std::strcmp(name, "vkEnumerateInstanceVersion") == 0 ? reinterpret_cast<PFN_vkVoidFunction>(&noDriver) : nullptr;
}
// Le uniche altre funzioni che llama.cpp chiama per nome. Servono una scheda già aperta: qui il driver c'è di sicuro.
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice device, const char* name) {
    static const auto f = reinterpret_cast<PFN_vkGetDeviceProcAddr>(find("vkGetDeviceProcAddr"));
    return f(device, name);
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceFeatures2(VkPhysicalDevice device, VkPhysicalDeviceFeatures2* features) {
    static const auto f = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(find("vkGetPhysicalDeviceFeatures2"));
    f(device, features);
}
VKAPI_ATTR void VKAPI_CALL vkCmdCopyBuffer(VkCommandBuffer commands, VkBuffer from, VkBuffer to, uint32_t count, const VkBufferCopy* regions) {
    static const auto f = reinterpret_cast<PFN_vkCmdCopyBuffer>(find("vkCmdCopyBuffer"));
    f(commands, from, to, count, regions);
}
}
