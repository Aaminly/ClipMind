#include "AiCredentials.h"
#ifdef Q_OS_MACOS
#include <Security/Security.h>
namespace {
CFMutableDictionaryRef query(const QString& id) {
    auto result=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
    auto account=CFStringCreateWithBytes(nullptr,reinterpret_cast<const UInt8*>(id.toUtf8().constData()),id.toUtf8().size(),kCFStringEncodingUTF8,false);
    CFDictionarySetValue(result,kSecClass,kSecClassGenericPassword);
    CFDictionarySetValue(result,kSecAttrService,CFSTR("tools.ai.clipboard.ai"));
    CFDictionarySetValue(result,kSecAttrAccount,account); CFRelease(account); return result;
}
}
bool AiCredentials::write(const QString& id,const QString& key) {
    auto q=query(id); const auto bytes=key.toUtf8();
    auto data=CFDataCreate(nullptr,reinterpret_cast<const UInt8*>(bytes.constData()),bytes.size());
    CFDictionarySetValue(q,kSecValueData,data);
    auto status=SecItemAdd(q,nullptr); CFRelease(data); CFRelease(q); return status==errSecSuccess;
}
bool AiCredentials::read(const QString& id,QString* key) {
    auto q=query(id); CFDictionarySetValue(q,kSecReturnData,kCFBooleanTrue); CFTypeRef result=nullptr;
    auto status=SecItemCopyMatching(q,&result); CFRelease(q);
    if(status!=errSecSuccess) return false;
    auto data=static_cast<CFDataRef>(result);
    *key=QString::fromUtf8(reinterpret_cast<const char*>(CFDataGetBytePtr(data)),CFDataGetLength(data)); CFRelease(result); return true;
}
bool AiCredentials::remove(const QString& id) {
    auto q=query(id); auto status=SecItemDelete(q); CFRelease(q); return status==errSecSuccess || status==errSecItemNotFound;
}
#elif defined(Q_OS_WIN)
#include <windows.h>
#include <wincred.h>
bool AiCredentials::write(const QString& id,const QString& key) {
    auto name=("ClipMind/AI/"+id).toStdWString(); const auto bytes=key.toUtf8(); CREDENTIALW value{};
    value.Type=CRED_TYPE_GENERIC; value.TargetName=name.data(); value.Persist=CRED_PERSIST_LOCAL_MACHINE;
    value.CredentialBlobSize=DWORD(bytes.size()); value.CredentialBlob=reinterpret_cast<BYTE*>(const_cast<char*>(bytes.constData()));
    return CredWriteW(&value,0);
}
bool AiCredentials::read(const QString& id,QString* key) {
    auto name=("ClipMind/AI/"+id).toStdWString(); PCREDENTIALW value=nullptr;
    if(!CredReadW(name.c_str(),CRED_TYPE_GENERIC,0,&value)) return false;
    *key=QString::fromUtf8(reinterpret_cast<char*>(value->CredentialBlob),value->CredentialBlobSize); CredFree(value); return true;
}
bool AiCredentials::remove(const QString& id) {
    auto name=("ClipMind/AI/"+id).toStdWString(); return CredDeleteW(name.c_str(),CRED_TYPE_GENERIC,0) || GetLastError()==ERROR_NOT_FOUND;
}
#endif
