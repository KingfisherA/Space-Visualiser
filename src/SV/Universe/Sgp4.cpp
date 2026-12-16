#include "Sgp4.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <string>

namespace SV::Universe
{
	namespace
	{
		constexpr double TWO_PI = 2.0 * std::numbers::pi;
		constexpr double DEGREES = std::numbers::pi / 180.0;
		constexpr double MINUTES_PER_DAY = 1440.0;
		constexpr double JULIAN_DATE_J2000 = 2451545.0;

		// WGS-72, as the element sets are fitted with
		constexpr double MU = 398600.8;            // km^3/s^2
		constexpr double EARTH_RADIUS = 6378.135;  // km
		constexpr double J2 = 0.001082616;
		constexpr double J3 = -0.00000253881;
		constexpr double J4 = -0.00000165597;
		constexpr double J3_OVER_J2 = J3 / J2;
		const double XKE = 60.0 / std::sqrt(EARTH_RADIUS * EARTH_RADIUS * EARTH_RADIUS / MU); // Earth radii^1.5 per minute

		// Orbits of this period (minutes) or longer are deep-space (SDP4)
		constexpr double DEEP_SPACE_PERIOD = 225.0;

		// ---- Parsing --------------------------------------------------------------------------

		std::string_view Field(const std::string_view line, const size_t first, const size_t last) // 1-based columns
		{
			if (line.size() < last)
				return {};
			return line.substr(first - 1, last - first + 1);
		}

		std::optional<double> Number(std::string_view text)
		{
			while (!text.empty() && text.front() == ' ')
				text.remove_prefix(1);
			while (!text.empty() && text.back() == ' ')
				text.remove_suffix(1);
			if (text.empty())
				return std::nullopt;
			const std::string copy(text);
			char* end = nullptr;
			const double value = std::strtod(copy.c_str(), &end);
			if (end == copy.c_str() || *end != '\0')
				return std::nullopt;
			return value;
		}

		// A number with an assumed leading decimal point and a power of ten: " 28098-4" is 0.28098e-4
		std::optional<double> ExponentNumber(std::string_view text)
		{
			while (!text.empty() && text.front() == ' ')
				text.remove_prefix(1);
			if (text.empty())
				return std::nullopt;
			double sign = 1.0;
			if (text.front() == '-' || text.front() == '+')
			{
				sign = text.front() == '-' ? -1.0 : 1.0;
				text.remove_prefix(1);
			}
			const size_t exponentAt = text.find_last_of("+-");
			if (exponentAt == std::string_view::npos || exponentAt == 0)
				return std::nullopt;
			const std::optional<double> mantissa = Number("0." + std::string(text.substr(0, exponentAt)));
			const std::optional<double> exponent = Number(text.substr(exponentAt));
			if (!mantissa || !exponent)
				return std::nullopt;
			return sign * *mantissa * std::pow(10.0, *exponent);
		}

		// The checksum in a line's last column: its digits added up, with each minus sign as 1
		bool ChecksumMatches(const std::string_view line)
		{
			if (line.size() < 69 || !std::isdigit((unsigned char)line[68]))
				return false;
			int sum = 0;
			for (size_t i = 0; i < 68; i++)
			{
				if (std::isdigit((unsigned char)line[i]))
					sum += line[i] - '0';
				else if (line[i] == '-')
					sum += 1;
			}
			return sum % 10 == line[68] - '0';
		}

		std::string_view TrimLine(std::string_view line)
		{
			while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
				line.remove_suffix(1);
			return line;
		}

		// Days since J2000.0 of a day of a year (1 at 0h on 1 January)
		double DaysSinceJ2000(const int year, const double dayOfYear)
		{
			// Julian date of 0h on 1 January, in the Gregorian calendar (the TLEs' years are 1957 to 2056)
			const int y = year - 1;
			const double january1 = 1721425.5 + 365.0 * y + y / 4 - y / 100 + y / 400;
			return january1 + (dayOfYear - 1.0) - JULIAN_DATE_J2000;
		}
	}

	std::optional<TwoLineElements> ParseTwoLineElements(const std::string_view name, std::string_view line1, std::string_view line2)
	{
		line1 = TrimLine(line1);
		line2 = TrimLine(line2);
		if (line1.size() < 69 || line2.size() < 69 || line1[0] != '1' || line2[0] != '2' ||
			!ChecksumMatches(line1) || !ChecksumMatches(line2))
			return std::nullopt;

		TwoLineElements elements;
		elements.name = std::string(TrimLine(name));
		if (elements.name.starts_with("0 "))
			elements.name = elements.name.substr(2);
		const std::optional<double> number = Number(Field(line1, 3, 7));
		const std::optional<double> year = Number(Field(line1, 19, 20));
		const std::optional<double> day = Number(Field(line1, 21, 32));
		const std::optional<double> bstar = ExponentNumber(Field(line1, 54, 61));
		const std::optional<double> inclination = Number(Field(line2, 9, 16));
		const std::optional<double> node = Number(Field(line2, 18, 25));
		const std::optional<double> eccentricity = Number("0." + std::string(Field(line2, 27, 33)));
		const std::optional<double> perigee = Number(Field(line2, 35, 42));
		const std::optional<double> anomaly = Number(Field(line2, 44, 51));
		const std::optional<double> motion = Number(Field(line2, 53, 63));
		if (!number || !year || !day || !bstar || !inclination || !node || !eccentricity || !perigee || !anomaly || !motion)
			return std::nullopt;

		elements.catalogueNumber = (int)*number;
		const int fullYear = (int)*year + (*year < 57.0 ? 2000 : 1900);
		elements.epoch = DaysSinceJ2000(fullYear, *day);
		elements.bstar = *bstar;
		elements.inclination = *inclination * DEGREES;
		elements.ascendingNode = *node * DEGREES;
		elements.eccentricity = *eccentricity;
		elements.argumentOfPerigee = *perigee * DEGREES;
		elements.meanAnomaly = *anomaly * DEGREES;
		elements.meanMotion = *motion;
		if (elements.name.empty())
			elements.name = std::to_string(elements.catalogueNumber);
		return elements;
	}

	std::vector<TwoLineElements> ParseTwoLineElementFile(const std::string_view text)
	{
		std::vector<std::string_view> lines;
		size_t start = 0;
		while (start < text.size())
		{
			size_t end = text.find('\n', start);
			if (end == std::string_view::npos)
				end = text.size();
			const std::string_view line = TrimLine(text.substr(start, end - start));
			if (!line.empty())
				lines.push_back(line);
			start = end + 1;
		}

		std::vector<TwoLineElements> sets;
		for (size_t i = 0; i + 1 < lines.size(); i++)
		{
			if (lines[i][0] != '1' || lines[i + 1][0] != '2')
				continue;
			const std::string_view name = i > 0 && lines[i - 1][0] != '2' && lines[i - 1][0] != '1' ? lines[i - 1] : std::string_view();
			if (const std::optional<TwoLineElements> elements = ParseTwoLineElements(name, lines[i], lines[i + 1]))
				sets.push_back(*elements);
			i++;
		}
		return sets;
	}

	// ---- The model --------------------------------------------------------------------------------

	Sgp4::Sgp4(const TwoLineElements& elementsIn) :
		elements(elementsIn)
	{
		constexpr double TWO_THIRDS = 2.0 / 3.0;
		const double ecco = elements.eccentricity;
		const double inclo = elements.inclination;
		const double argpo = elements.argumentOfPerigee;
		const double mo = elements.meanAnomaly;
		const double noKozai = elements.meanMotion * TWO_PI / MINUTES_PER_DAY; // Radians per minute
		if (noKozai <= 0.0 || ecco < 0.0 || ecco >= 1.0)
			return;

		// The mean motion and semi-major axis, recovered from Kozai's mean motion (initl)
		const double eccsq = ecco * ecco;
		const double omeosq = 1.0 - eccsq;
		const double rteosq = std::sqrt(omeosq);
		cosio = std::cos(inclo);
		const double cosio2 = cosio * cosio;
		const double ak = std::pow(XKE / noKozai, TWO_THIRDS);
		const double d1 = 0.75 * J2 * (3.0 * cosio2 - 1.0) / (rteosq * omeosq);
		double del = d1 / (ak * ak);
		const double adel = ak * (1.0 - del * del - del * (1.0 / 3.0 + 134.0 * del * del / 81.0));
		del = d1 / (adel * adel);
		noUnkozai = noKozai / (1.0 + del);
		ao = std::pow(XKE / noUnkozai, TWO_THIRDS);
		sinio = std::sin(inclo);
		const double po = ao * omeosq;
		const double con42 = 1.0 - 5.0 * cosio2;
		con41 = -con42 - cosio2 - cosio2;
		const double posq = po * po;
		const double rp = ao * (1.0 - ecco);

		if (TWO_PI / noUnkozai >= DEEP_SPACE_PERIOD)
			return;

		// sgp4init
		const double ss = 78.0 / EARTH_RADIUS + 1.0;
		const double qzms2t = std::pow((120.0 - 78.0) / EARTH_RADIUS, 4.0);
		simple = rp < 220.0 / EARTH_RADIUS + 1.0;
		double sfour = ss;
		double qzms24 = qzms2t;
		const double perigee = (rp - 1.0) * EARTH_RADIUS;
		if (perigee < 156.0)
		{
			sfour = perigee < 98.0 ? 20.0 : perigee - 78.0;
			qzms24 = std::pow((120.0 - sfour) / EARTH_RADIUS, 4.0);
			sfour = sfour / EARTH_RADIUS + 1.0;
		}
		const double pinvsq = 1.0 / posq;
		const double tsi = 1.0 / (ao - sfour);
		eta = ao * ecco * tsi;
		const double etasq = eta * eta;
		const double eeta = ecco * eta;
		const double psisq = std::abs(1.0 - etasq);
		const double coef = qzms24 * std::pow(tsi, 4.0);
		const double coef1 = coef / std::pow(psisq, 3.5);
		const double cc2 = coef1 * noUnkozai *
						   (ao * (1.0 + 1.5 * etasq + eeta * (4.0 + etasq)) +
							0.375 * J2 * tsi / psisq * con41 * (8.0 + 3.0 * etasq * (8.0 + etasq)));
		const double bstar = elements.bstar;
		cc1 = bstar * cc2;
		const double cc3 = ecco > 1.0e-4 ? -2.0 * coef * tsi * J3_OVER_J2 * noUnkozai * sinio / ecco : 0.0;
		x1mth2 = 1.0 - cosio2;
		cc4 = 2.0 * noUnkozai * coef1 * ao * omeosq *
			  (eta * (2.0 + 0.5 * etasq) + ecco * (0.5 + 2.0 * etasq) -
			   J2 * tsi / (ao * psisq) *
				   (-3.0 * con41 * (1.0 - 2.0 * eeta + etasq * (1.5 - 0.5 * eeta)) +
					0.75 * x1mth2 * (2.0 * etasq - eeta * (1.0 + etasq)) * std::cos(2.0 * argpo)));
		cc5 = 2.0 * coef1 * ao * omeosq * (1.0 + 2.75 * (etasq + eeta) + eeta * etasq);
		const double cosio4 = cosio2 * cosio2;
		const double temp1 = 1.5 * J2 * pinvsq * noUnkozai;
		const double temp2 = 0.5 * temp1 * J2 * pinvsq;
		const double temp3 = -0.46875 * J4 * pinvsq * pinvsq * noUnkozai;
		mdot = noUnkozai + 0.5 * temp1 * rteosq * con41 + 0.0625 * temp2 * rteosq * (13.0 - 78.0 * cosio2 + 137.0 * cosio4);
		argpdot = -0.5 * temp1 * con42 + 0.0625 * temp2 * (7.0 - 114.0 * cosio2 + 395.0 * cosio4) +
				  temp3 * (3.0 - 36.0 * cosio2 + 49.0 * cosio4);
		const double xhdot1 = -temp1 * cosio;
		nodedot = xhdot1 + (0.5 * temp2 * (4.0 - 19.0 * cosio2) + 2.0 * temp3 * (3.0 - 7.0 * cosio2)) * cosio;
		omgcof = bstar * cc3 * std::cos(argpo);
		xmcof = ecco > 1.0e-4 ? -TWO_THIRDS * coef * bstar / eeta : 0.0;
		nodecf = 3.5 * omeosq * xhdot1 * cc1;
		t2cof = 1.5 * cc1;
		const double opposite = std::abs(cosio + 1.0) > 1.5e-12 ? 1.0 + cosio : 1.5e-12;
		xlcof = -0.25 * J3_OVER_J2 * sinio * (3.0 + 5.0 * cosio) / opposite;
		aycof = -0.5 * J3_OVER_J2 * sinio;
		delmo = std::pow(1.0 + eta * std::cos(mo), 3.0);
		sinmao = std::sin(mo);
		x7thm1 = 7.0 * cosio2 - 1.0;

		if (!simple)
		{
			const double cc1sq = cc1 * cc1;
			d2 = 4.0 * ao * tsi * cc1sq;
			const double temp = d2 * tsi * cc1 / 3.0;
			d3 = (17.0 * ao + sfour) * temp;
			d4 = 0.5 * temp * ao * tsi * (221.0 * ao + 31.0 * sfour) * cc1;
			t3cof = d2 + 2.0 * cc1sq;
			t4cof = 0.25 * (3.0 * d3 + cc1 * (12.0 * d2 + 10.0 * cc1sq));
			t5cof = 0.2 * (3.0 * d4 + 12.0 * cc1 * d3 + 6.0 * d2 * d2 + 15.0 * cc1sq * (2.0 * d2 + cc1sq));
		}
		valid = true;
	}

	double Sgp4::GetPeriod() const noexcept
	{
		return noUnkozai > 0.0 ? TWO_PI / noUnkozai : 0.0;
	}

	bool Sgp4::Propagate(const double t, glm::dvec3& position, glm::dvec3& velocity) const
	{
		if (!valid)
			return false;
		constexpr double TWO_THIRDS = 2.0 / 3.0;

		// Secular gravity and atmospheric drag
		const double xmdf = elements.meanAnomaly + mdot * t;
		const double argpdf = elements.argumentOfPerigee + argpdot * t;
		const double nodedf = elements.ascendingNode + nodedot * t;
		double argpm = argpdf;
		double mm = xmdf;
		const double t2 = t * t;
		double nodem = nodedf + nodecf * t2;
		double tempa = 1.0 - cc1 * t;
		double tempe = elements.bstar * cc4 * t;
		double templ = t2cof * t2;
		if (!simple)
		{
			const double delomg = omgcof * t;
			const double delm = xmcof * (std::pow(1.0 + eta * std::cos(xmdf), 3.0) - delmo);
			const double temp = delomg + delm;
			mm = xmdf + temp;
			argpm = argpdf - temp;
			const double t3 = t2 * t;
			const double t4 = t3 * t;
			tempa = tempa - d2 * t2 - d3 * t3 - d4 * t4;
			tempe = tempe + elements.bstar * cc5 * (std::sin(mm) - sinmao);
			templ = templ + t3cof * t3 + t4 * (t4cof + t * t5cof);
		}

		double nm = noUnkozai;
		double em = elements.eccentricity;
		const double am = std::pow(XKE / nm, TWO_THIRDS) * tempa * tempa;
		nm = XKE / std::pow(am, 1.5);
		em = em - tempe;
		if (em >= 1.0 || em < -0.001 || am <= 0.0)
			return false;
		em = std::max(em, 1.0e-6);
		mm = mm + noUnkozai * templ;
		double xlm = mm + argpm + nodem;
		nodem = std::fmod(nodem, TWO_PI);
		argpm = std::fmod(argpm, TWO_PI);
		xlm = std::fmod(xlm, TWO_PI);
		mm = std::fmod(xlm - argpm - nodem, TWO_PI);

		// Long-period periodics
		const double axnl = em * std::cos(argpm);
		double temp = 1.0 / (am * (1.0 - em * em));
		const double aynl = em * std::sin(argpm) + temp * aycof;
		const double xl = mm + argpm + nodem + temp * xlcof * axnl;

		// Kepler's equation
		const double u = std::fmod(xl - nodem, TWO_PI);
		double eo1 = u;
		double sineo1 = 0.0, coseo1 = 0.0;
		double tem5 = 9999.9;
		for (int iteration = 0; iteration < 10 && std::abs(tem5) >= 1.0e-12; iteration++)
		{
			sineo1 = std::sin(eo1);
			coseo1 = std::cos(eo1);
			tem5 = 1.0 - coseo1 * axnl - sineo1 * aynl;
			tem5 = (u - aynl * coseo1 + axnl * sineo1 - eo1) / tem5;
			tem5 = std::clamp(tem5, -0.95, 0.95);
			eo1 += tem5;
		}

		// Short-period periodics
		const double ecose = axnl * coseo1 + aynl * sineo1;
		const double esine = axnl * sineo1 - aynl * coseo1;
		const double el2 = axnl * axnl + aynl * aynl;
		const double pl = am * (1.0 - el2);
		if (pl < 0.0)
			return false;
		const double rl = am * (1.0 - ecose);
		const double rdotl = std::sqrt(am) * esine / rl;
		const double rvdotl = std::sqrt(pl) / rl;
		const double betal = std::sqrt(1.0 - el2);
		temp = esine / (1.0 + betal);
		const double sinu = am / rl * (sineo1 - aynl - axnl * temp);
		const double cosu = am / rl * (coseo1 - axnl + aynl * temp);
		double su = std::atan2(sinu, cosu);
		const double sin2u = (cosu + cosu) * sinu;
		const double cos2u = 1.0 - 2.0 * sinu * sinu;
		temp = 1.0 / pl;
		const double temp1 = 0.5 * J2 * temp;
		const double temp2 = temp1 * temp;

		const double mrt = rl * (1.0 - 1.5 * temp2 * betal * con41) + 0.5 * temp1 * x1mth2 * cos2u;
		su = su - 0.25 * temp2 * x7thm1 * sin2u;
		const double xnode = nodem + 1.5 * temp2 * cosio * sin2u;
		const double xinc = elements.inclination + 1.5 * temp2 * cosio * sinio * cos2u;
		const double mvt = rdotl - nm * temp1 * x1mth2 * sin2u / XKE;
		const double rvdot = rvdotl + nm * temp1 * (x1mth2 * cos2u + 1.5 * con41) / XKE;
		if (mrt < 1.0)
			return false; // Below the surface: decayed

		// Orientation vectors
		const double sinsu = std::sin(su), cossu = std::cos(su);
		const double snod = std::sin(xnode), cnod = std::cos(xnode);
		const double sini = std::sin(xinc), cosi = std::cos(xinc);
		const double xmx = -snod * cosi;
		const double xmy = cnod * cosi;
		const glm::dvec3 ux(xmx * sinsu + cnod * cossu, xmy * sinsu + snod * cossu, sini * sinsu);
		const glm::dvec3 vx(xmx * cossu - cnod * sinsu, xmy * cossu - snod * sinsu, sini * cossu);
		const double kmPerSecond = EARTH_RADIUS * XKE / 60.0;
		position = mrt * EARTH_RADIUS * ux;
		velocity = (mvt * ux + rvdot * vx) * kmPerSecond;
		return true;
	}

	double GreenwichMeanSiderealTime(const double daysSinceJ2000)
	{
		const double centuries = daysSinceJ2000 / 36525.0;
		// Seconds of time
		const double seconds = -6.2e-6 * centuries * centuries * centuries + 0.093104 * centuries * centuries +
							   (876600.0 * 3600.0 + 8640184.812866) * centuries + 67310.54841;
		double angle = std::fmod(seconds * DEGREES / 240.0, TWO_PI);
		if (angle < 0.0)
			angle += TWO_PI;
		return angle;
	}
}
