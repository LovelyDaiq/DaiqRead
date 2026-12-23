# PHP HTTPS API 部署

要求：PHP 8.1+、PDO MySQL、MySQL 5.7/8.x、支持 TLS 的 Web 服务器。它们都安装在服务器，不是用户电脑的插件。

1. 在 MySQL 执行工程根目录 schema.sql。表为 selogin.selogin，保留旧进度。若已存在同名不同结构的表，先对比结构，不要删除旧表。
2. 将 progress.php、protocol.php 放到站点的 reader 目录，使路径为 /reader/progress.php。不要上传 test.php、配置模板、源工程或小说。
3. 将 config.example.php 复制到网站公开目录之外的 /etc/daiqread/config.php，填写数据库密码。提供的账号是 selogin；同机 MySQL 可用 127.0.0.1，按实际授权修改。该文件只允许服务账户读取。PHP 配置默认从该位置读取，或通过 DAIQREAD_CONFIG 指定绝对路径。
4. 当前客户端不使用阅读密码，进度接口也不接收 Authorization 头。请仅通过 HTTPS、访问控制和数据库权限保护接口。
5. 为 82.156.232.142 配置受信任、SAN 含该 IP 的服务器证书，提供完整证书链，开放 TCP 40100。若已有证书只匹配域名，请改用那个域名并在客户端 reader.ini 覆盖 URL。自签名证书不会被程序自动接受。
6. Nginx 用户参考 nginx.example.conf，将其合并进现有配置，修改证书路径、站点路径、PHP-FPM socket；不要覆盖已有站点。宝塔等面板也可创建对应路径，关键是传入 HTTPS=on，PHP 本身必须只通过可信 TLS 入口访问。
7. 数据库仅向 PHP 服务开放，账号只需 selogin 表的 SELECT、INSERT、UPDATE 权限。不要在访问日志中记录 Authorization 请求头或请求体。

先运行：

```sh
php -l protocol.php
php -l progress.php
php -l config.example.php
php test.php
```

测试文件保留在服务器私有目录或部署前本地运行，不必放在网站公开目录。

然后使用阅读器验证：选书读取 → 翻到新位置 → 正常关闭 → 重新登录并选择同一本书。MySQL 中检查 reader_id='shared' 对应记录是否更新。当前没有服务器管理登录信息，因此本次仅交付部署文件，没有替你修改服务器配置或执行 SQL。

## 协议

POST /reader/progress.php，Content-Type: application/x-www-form-urlencoded。

读取请求：action=load&book=0，成功响应：OK <从0开始的章节下标> <章内UTF-16偏移> 加换行；尚无进度：NONE 加换行。

保存请求：action=save&count=1&book0=0&chapter0=3&offset0=120。count 可以是 1 或 2；第二本字段为 book1/chapter1/offset1。所有参数先校验，再在一个事务中保存。成功提交后才返回 SAVED 加换行。

错误：400 参数/HTTPS 错误，401 未授权，405 方法不对，413 过大，415 内容类型错误，429 频率限制，503 配置/数据库不可用。不向客户端暴露 SQL 或密码。

chapter_index/char_offset 从现有程序沿用，小说 CR 被移除后的 UTF-16 偏移。不要随意替换小说版本，否则旧章节位置可能不对应新内容。
