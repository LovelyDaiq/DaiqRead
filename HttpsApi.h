#pragma once
#include <winhttp.h>
#pragma comment(lib,"winhttp.lib")
struct InternetHandle {
    HINTERNET h=nullptr;
    explicit InternetHandle(HINTERNET value):h(value){}
    ~InternetHandle(){if(h)WinHttpCloseHandle(h);}
    operator HINTERNET() const{return h;}
    InternetHandle(const InternetHandle&)=delete;
};
bool ApiRequest(const std::wstring& url,const std::wstring& key,const std::string& body,std::string& result,std::wstring& error) {
    URL_COMPONENTS parts={sizeof(parts)};parts.dwHostNameLength=parts.dwUrlPathLength=parts.dwExtraInfoLength=parts.dwUserNameLength=parts.dwPasswordLength=(DWORD)-1;
    if(!WinHttpCrackUrl(url.c_str(),0,0,&parts)||parts.nScheme!=INTERNET_SCHEME_HTTPS||!parts.dwHostNameLength||parts.dwUserNameLength||parts.dwPasswordLength||parts.dwExtraInfoLength){error=L"API 必须是无查询参数、无账号信息的 HTTPS 完整地址";return false;}
    std::wstring host(parts.lpszHostName,parts.dwHostNameLength),path(parts.lpszUrlPath,parts.dwUrlPathLength);
    if(path.empty())path=L"/";
    InternetHandle session(WinHttpOpen(L"DaiqRead/2.0",WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
    if(!session.h){error=L"无法初始化 HTTPS";return false;}
    DWORD protocols=WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
    if(!WinHttpSetOption(session,WINHTTP_OPTION_SECURE_PROTOCOLS,&protocols,sizeof(protocols))){error=L"系统不支持 TLS 1.2，请更新 Windows 7 SP1 的系统补丁";return false;}
    WinHttpSetTimeouts(session,5000,5000,5000,5000);
    InternetHandle connection(WinHttpConnect(session,host.c_str(),parts.nPort,0));
    if(!connection.h){error=L"无法连接 HTTPS 服务器";return false;}
    InternetHandle request(WinHttpOpenRequest(connection,L"POST",path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE));
    if(!request.h){error=L"无法创建 HTTPS 请求";return false;}
    DWORD redirects=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if(!WinHttpSetOption(request,WINHTTP_OPTION_REDIRECT_POLICY,&redirects,sizeof(redirects))){error=L"无法设置请求安全策略";return false;}
    std::wstring headers=L"Content-Type: application/x-www-form-urlencoded\r\n";
    bool sent=WinHttpSendRequest(request,headers.c_str(),(DWORD)-1,(void*)body.data(),static_cast<DWORD>(body.size()),static_cast<DWORD>(body.size()),0)!=FALSE;
    SecureZeroMemory(&headers[0],headers.size()*sizeof(wchar_t));
    if(!sent||!WinHttpReceiveResponse(request,nullptr)){error=L"HTTPS 连接失败（错误 "+std::to_wstring(GetLastError())+L"），请检查网络、TLS 和证书是否包含服务器 IP";return false;}
    DWORD status=0,size=sizeof(status);
    if(!WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&status,&size,WINHTTP_NO_HEADER_INDEX)){error=L"无法读取 HTTP 状态";return false;}
    result.clear();char buffer[1024];DWORD read=0;ULONGLONG start=GetTickCount64();
    do {
        if(GetTickCount64()-start>15000){error=L"API 响应超时";return false;}
        if(!WinHttpReadData(request,buffer,sizeof(buffer),&read)){error=L"无法读取 API 响应";return false;}
        if(result.size()+read>4096){error=L"API 响应过大";return false;}result.append(buffer,read);
    }while(read);
    if(status!=200){
        std::wstring reason=L"服务器接口异常";
        if(result=="NOT_CONFIGURED\n")reason=L"PHP 无法读取数据库配置，请检查 /etc/daiqread/config.php 和 open_basedir";
        else if(result=="UNAVAILABLE\n")reason=L"PHP 数据库操作失败，请检查 PDO MySQL 扩展、账号权限及 selogin 表结构";
        else if(result=="DB_DRIVER_MISSING\n")reason=L"服务器 PHP 8.2 未安装或启用 PDO MySQL 扩展";
        else if(result=="DB_AUTH_FAILED\n")reason=L"MySQL 拒绝数据库账号，请检查密码及账号来源主机权限";
        else if(result=="DB_CONNECT_FAILED\n")reason=L"PHP 无法连接 MySQL，请检查数据库地址、端口和服务状态";
        else if(result=="DB_SCHEMA_MISSING\n")reason=L"数据库、表或字段不存在，请核对 selogin.selogin 与 schema.sql";
        else if(result=="DB_PERMISSION_DENIED\n")reason=L"数据库账号缺少 SELECT、INSERT 或 UPDATE 权限";
        else if(status==401)reason=L"服务器密钥验证失败";
        else if(status==404)reason=L"接口路径不存在";
        else if(status==429)reason=L"请求过于频繁，请稍后再试";
        error=L"HTTP "+std::to_wstring(status)+L"："+reason;return false;
    }
    return true;
}
bool ParseProgress(const std::string& reply,bool& found,int& chapter,size_t& offset) {
    if(reply=="NONE\n"){found=false;return true;}
    std::istringstream input(reply);std::string tag,extra;long long c=-1,o=-1;
    if(!(input>>tag>>c>>o)||tag!="OK"||c<0||c>1000000||o<0||o>0x7fffffff || (input>>extra))return false;
    found=true;chapter=static_cast<int>(c);offset=static_cast<size_t>(o);return true;
}
