// MySQL's ENCODE(str, pass_str) and DECODE(crypt_str, pass_str) (MySQL 3.23 to 5.7; removed in 8.0), which the
// original uses for endl_accounts.password with the key 'eoeokeyendl'. Reimplemented from the documented algorithm
// (sql_crypt.cc / password.c: hash_password, randominit, my_rnd), so an imported MySQL database decodes the same
// and a password the port encodes reads back on a MySQL server.
#pragma once

#include <string>
#include <string_view>

namespace verity::db {

std::string MysqlEncode(std::string_view plain, std::string_view key);
std::string MysqlDecode(std::string_view crypt, std::string_view key);

} // namespace verity::db
