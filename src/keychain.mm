#include "core.h"
#import <Foundation/Foundation.h>
#import <Security/Security.h>
namespace {
NSMutableDictionary *entry(const QString &uuid) {
    return [@{
        (__bridge id)kSecClass : (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService : @"mqtt-dashboard.password",
        (__bridge id)kSecAttrAccount : uuid.toNSString()
    } mutableCopy];
}
} // namespace
bool saveSecret(const QString &uuid, const QString &password) {
    auto query = entry(uuid);
    auto request = (__bridge CFDictionaryRef)query;
    if (password.isEmpty()) {
        auto status = SecItemDelete(request);
        return status == errSecSuccess || status == errSecItemNotFound;
    }
    NSDictionary *fields =
        @{(__bridge id)kSecValueData : [password.toNSString() dataUsingEncoding:NSUTF8StringEncoding]};
    auto status = SecItemUpdate(request, (__bridge CFDictionaryRef)fields);
    if (status == errSecItemNotFound) {
        [query addEntriesFromDictionary:fields];
        status = SecItemAdd(request, nullptr);
    }
    return status == errSecSuccess;
}
std::optional<QString> loadSecret(const QString &uuid) {
    auto query = entry(uuid);
    query[(__bridge id)kSecReturnData] = @YES;
    CFTypeRef result{};
    if (SecItemCopyMatching((__bridge CFDictionaryRef)query, &result) != errSecSuccess)
        return {};
    NSData *value = CFBridgingRelease(result);
    return QString::fromUtf8(QByteArray::fromNSData(value));
}
