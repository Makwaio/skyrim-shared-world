#include <TiltedOnlinePCH.h>

#include <Events/PapyrusFunctionRegisterEvent.h>

#include <Services/PapyrusService.h>

// The game keeps every word once, spelled the way it came up first: "Cast" may be there as "cast"
static String KeyOf(const String& acNamespace, const String& acFunction) noexcept
{
    String key = acNamespace + "::" + acFunction;
    for (char& letter : key)
        letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    return key;
}

PapyrusService::PapyrusService(entt::dispatcher& aDispatcher) noexcept
{
    m_papyrusFunctionRegisterConnection = aDispatcher.sink<PapyrusFunctionRegisterEvent>().connect<&PapyrusService::HandlePapyrusFunctionEvent>(this);
}

const void* PapyrusService::Get(const String& acNamespace, const String& acFunction) const noexcept
{
    const auto itor = m_functions.find(KeyOf(acNamespace, acFunction));
    if (itor != std::end(m_functions))
        return itor->second;

    return nullptr;
}

void PapyrusService::HandlePapyrusFunctionEvent(const PapyrusFunctionRegisterEvent& acEvent) noexcept
{
    m_functions[KeyOf(acEvent.Namespace, acEvent.Name)] = acEvent.Function;
}
