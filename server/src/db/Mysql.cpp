// The MariaDB/MySQL backend ([database] backend = mysql): the original's SQL text runs as written, on the server the
// original was made for. Boost.MySQL (BSL-1.0) speaks the protocol; nothing else is linked.
//
// The connection uses latin1, so the bytes the game stores (Windows-1252 text from the client) reach the columns
// unchanged, as they did through the original's ODBC link. Result values come back in the text forms the SQLite
// backend gives: integers in decimal, dates as 'YYYY-MM-DD', NULL as nullopt.
#include "db/Database.h"

#include <boost/asio/io_context.hpp>
#include <boost/mysql/any_connection.hpp>
#include <boost/mysql/column_type.hpp>
#include <boost/mysql/connect_params.hpp>
#include <boost/mysql/error_with_diagnostics.hpp>
#include <boost/mysql/field_view.hpp>
#include <boost/mysql/metadata.hpp>
#include <boost/mysql/mysql_collations.hpp>
#include <boost/mysql/results.hpp>
#include <boost/mysql/row_view.hpp>

#include <chrono>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace verity::db {

namespace {

namespace mysql = boost::mysql;

FieldKind kindOf(mysql::column_type type)
{
    switch (type) {
    case mysql::column_type::tinyint:
    case mysql::column_type::smallint:
    case mysql::column_type::mediumint:
    case mysql::column_type::int_:
    case mysql::column_type::bigint:
    case mysql::column_type::year:
    case mysql::column_type::bit:
        return FieldKind::Integer;
    case mysql::column_type::float_:
    case mysql::column_type::double_:
    case mysql::column_type::decimal:
        return FieldKind::Float;
    case mysql::column_type::date:
        return FieldKind::Date;
    default:
        return FieldKind::Text;
    }
}

std::string twoDigits(unsigned value)
{
    char text[8] = {};
    std::snprintf(text, sizeof text, "%02u", value);
    return text;
}

std::string textOf(const mysql::field_view& f)
{
    switch (f.kind()) {
    case mysql::field_kind::int64:
        return std::to_string(f.get_int64());
    case mysql::field_kind::uint64:
        return std::to_string(f.get_uint64());
    case mysql::field_kind::string:
        return std::string(f.get_string());
    case mysql::field_kind::blob: {
        const auto b = f.get_blob();
        return std::string(reinterpret_cast<const char*>(b.data()), b.size());
    }
    case mysql::field_kind::float_: {
        char text[32] = {};
        std::snprintf(text, sizeof text, "%.7g", static_cast<double>(f.get_float()));
        return text;
    }
    case mysql::field_kind::double_: {
        char text[32] = {};
        std::snprintf(text, sizeof text, "%.15g", f.get_double());
        return text;
    }
    case mysql::field_kind::date: {
        const mysql::date d = f.get_date();
        char text[16] = {};
        std::snprintf(text, sizeof text, "%04u-", static_cast<unsigned>(d.year()));
        return text + twoDigits(d.month()) + "-" + twoDigits(d.day());
    }
    case mysql::field_kind::datetime: {
        const mysql::datetime d = f.get_datetime();
        char text[32] = {};
        std::snprintf(text, sizeof text, "%04u-%02u-%02u %02u:%02u:%02u", static_cast<unsigned>(d.year()),
                      static_cast<unsigned>(d.month()), static_cast<unsigned>(d.day()), static_cast<unsigned>(d.hour()),
                      static_cast<unsigned>(d.minute()), static_cast<unsigned>(d.second()));
        return text;
    }
    case mysql::field_kind::time: {
        const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(f.get_time()).count();
        const long long magnitude = seconds < 0 ? -seconds : seconds;
        char text[32] = {};
        std::snprintf(text, sizeof text, "%s%02lld:%02lld:%02lld", seconds < 0 ? "-" : "", magnitude / 3600,
                      (magnitude / 60) % 60, magnitude % 60);
        return text;
    }
    case mysql::field_kind::null:
        break;
    }
    return "";
}

class MysqlConnection final : public Connection {
public:
    explicit MysqlConnection(Config config) : config_(std::move(config)) {}
    ~MysqlConnection() override { close(); }
    MysqlConnection(const MysqlConnection&) = delete;
    MysqlConnection& operator=(const MysqlConnection&) = delete;
    MysqlConnection(MysqlConnection&&) = delete;
    MysqlConnection& operator=(MysqlConnection&&) = delete;

    void open() override
    {
        close();
        mysql::connect_params params;
        params.server_address.emplace_host_and_port(config_.host, static_cast<unsigned short>(config_.port));
        params.username = config_.user;
        params.password = config_.password;
        params.database = config_.database;
        params.connection_collation = mysql::mysql_collations::latin1_swedish_ci;
        params.ssl = mysql::ssl_mode::enable; // TLS when the server offers it
        auto connection = std::make_unique<mysql::any_connection>(io_);
        connection->set_meta_mode(mysql::metadata_mode::full); // column names: FieldByName needs them
        run([&] { connection->connect(params); }, "connect to " + where());
        connection_ = std::move(connection);
        // The storage rules of the MySQL 4/5 servers the original ran on (non-strict: values are cut and clamped,
        // not refused); newer servers default to strict mode (docs/server/SCHEMA.md).
        mysql::results r;
        execute("SET SESSION sql_mode = ''", r);
    }

    void close() override
    {
        if (connection_) {
            try {
                connection_->close();
            } catch (const std::exception&) { // NOLINT(bugprone-empty-catch): the link is gone either way
            }
            connection_.reset();
        }
    }

    bool isOpen() const override { return connection_ != nullptr; }

    std::unique_ptr<ResultSet> query(const std::string& sql) override
    {
        mysql::results r;
        execute(sql, r);
        auto result = std::make_unique<ResultSet>();
        for (const mysql::metadata& column : r.meta()) {
            result->names.emplace_back(column.column_name());
            result->kinds.push_back(kindOf(column.type()));
        }
        for (const mysql::row_view row : r.rows()) {
            std::vector<std::optional<std::string>> values;
            values.reserve(row.size());
            for (const mysql::field_view f : row) {
                if (f.is_null()) {
                    values.emplace_back(std::nullopt);
                } else {
                    values.emplace_back(textOf(f));
                }
            }
            result->rows.push_back(std::move(values));
        }
        return result;
    }

    long long exec(const std::string& sql) override
    {
        mysql::results r;
        execute(sql, r);
        return static_cast<long long>(r.affected_rows());
    }

private:
    std::string where() const
    {
        return "mysql " + (config_.user.empty() ? std::string() : config_.user + "@") + config_.host + ":" +
               std::to_string(config_.port) + "/" + config_.database;
    }

    void execute(const std::string& sql, mysql::results& r)
    {
        if (!connection_) {
            throw Error("MySQL: not connected");
        }
        run([&] { connection_->execute(sql, r); }, "query");
    }

    // Runs a Boost.MySQL call; its error becomes db::Error with the server's message (never the password).
    template <class F> static void run(F&& call, const std::string& what)
    {
        try {
            call();
        } catch (const mysql::error_with_diagnostics& e) {
            const std::string server(e.get_diagnostics().server_message());
            throw Error("MySQL " + what + ": " + (server.empty() ? e.code().message() : server));
        } catch (const boost::system::system_error& e) {
            throw Error("MySQL " + what + ": " + e.code().message());
        }
    }

    Config config_;
    boost::asio::io_context io_;
    std::unique_ptr<mysql::any_connection> connection_;
};

} // namespace

std::unique_ptr<Connection> MakeMysqlConnection(const Config& config)
{
    return std::make_unique<MysqlConnection>(config);
}

} // namespace verity::db
