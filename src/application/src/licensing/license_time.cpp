#include "application/licensing/license.hpp"
#include <stdexcept>

namespace dsd::application::licensing {
LicenseTime license_now() {
    return std::chrono::time_point_cast<std::chrono::milliseconds>(std::chrono::system_clock::now());
}

LicenseTime parse_license_time(std::string_view text) {
    // Exact Date.toISOString() form emitted by this server: YYYY-MM-DDTHH:mm:ss.sssZ.
    if (text.size() != 24 || text[4] != '-' || text[7] != '-' || text[10] != 'T' || text[13] != ':' ||
        text[16] != ':' || text[19] != '.' || text[23] != 'Z')
        throw std::invalid_argument("Invalid license UTC timestamp format.");
    auto number = [&](std::size_t offset, std::size_t count) {
        int value = 0;
        for (std::size_t i = offset; i < offset + count; ++i) {
            if (text[i] < '0' || text[i] > '9')
                throw std::invalid_argument("Invalid license timestamp digit.");
            value = value * 10 + text[i] - '0';
        }
        return value;
    };
    const int y = number(0, 4), m = number(5, 2), d = number(8, 2);
    const int h = number(11, 2), minute = number(14, 2), second = number(17, 2), ms = number(20, 3);
    const std::chrono::year_month_day date{std::chrono::year(y), std::chrono::month(m), std::chrono::day(d)};
    if (y < 1970 || !date.ok() || h > 23 || minute > 59 || second > 59)
        throw std::invalid_argument("Invalid license timestamp calendar value.");
    return std::chrono::sys_days(date) + std::chrono::hours(h) + std::chrono::minutes(minute) +
           std::chrono::seconds(second) + std::chrono::milliseconds(ms);
}
} // namespace dsd::application::licensing
