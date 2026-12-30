<?xml version="1.0"?>
<xsl:stylesheet xmlns:xsl="http://www.w3.org/1999/XSL/Transform"
  xmlns:xt="http://www.jclark.com/xt"
  extension-element-prefixes="xt" version="1.0">
  <xsl:include href="commonTemplates.xsl"/>
  <xsl:strip-space elements="*"/>
  <xsl:param name="units" select="units"/>
  <xsl:output method="text" encoding="utf-8"/>

  <xsl:variable name="fs" select="','"/>
  <xsl:variable name="lf" select="'&#xa;'"/>

  <xsl:template name="EscapeQuotes">
    <xsl:param name="value"/>
    <xsl:choose>
      <xsl:when test="contains($value, $quote)">
        <xsl:value-of select="concat(substring-before($value, $quote), $quote, $quote)"/>
        <xsl:call-template name="EscapeQuotes">
          <xsl:with-param name="value" select="substring-after($value, $quote)"/>
        </xsl:call-template>
      </xsl:when>
      <xsl:otherwise>
        <xsl:value-of select="$value"/>
      </xsl:otherwise>
    </xsl:choose>
  </xsl:template>

  <xsl:template name="CsvEscape">
    <xsl:param name="value"/>
    <xsl:choose>
      <xsl:when test="contains($value, $fs)">
        <xsl:value-of select="$quote"/>
        <xsl:call-template name="EscapeQuotes">
          <xsl:with-param name="value" select="$value"/>
        </xsl:call-template>
        <xsl:value-of select="$quote"/>
      </xsl:when>
      <xsl:when test="contains($value, $lf)">
        <xsl:value-of select="$quote"/>
        <xsl:call-template name="EscapeQuotes">
          <xsl:with-param name="value" select="$value"/>
        </xsl:call-template>
        <xsl:value-of select="$quote"/>
      </xsl:when>
      <xsl:when test="contains($value, $quote)">
        <xsl:value-of select="$quote"/>
        <xsl:call-template name="EscapeQuotes">
          <xsl:with-param name="value" select="$value"/>
        </xsl:call-template>
        <xsl:value-of select="$quote"/>
      </xsl:when>
      <xsl:otherwise>
        <xsl:value-of select="$value"/>
      </xsl:otherwise>
    </xsl:choose>
  </xsl:template>

  <xsl:template match="/divelog/dives">
    <!-- Find the maximum number of cylinders used on a dive -->
    <xsl:variable name="cylinders">
      <xsl:for-each select="dive|trip/dive">
        <xsl:sort select="count(cylinder)" data-type="number" order="descending"/>
        <xsl:if test="position() = 1">
          <xsl:value-of select="count(cylinder)"/>
        </xsl:if>
      </xsl:for-each>
    </xsl:variable>

    <xsl:choose>
      <xsl:when test="$units = 1">
        <xsl:call-template name="printHeaders">
          <xsl:with-param name="cylinders" select="$cylinders"/>
          <xsl:with-param name="volumeUnits" select="'cuft'"/>
          <xsl:with-param name="distanceUnits" select="'ft'"/>
          <xsl:with-param name="temperatureUnits" select="'F'"/>
          <xsl:with-param name="pressureUnits" select="'psi'"/>
          <xsl:with-param name="massUnits" select="'lbs'"/>
        </xsl:call-template>
      </xsl:when>
      <xsl:otherwise>
        <xsl:call-template name="printHeaders">
          <xsl:with-param name="cylinders" select="$cylinders"/>
          <xsl:with-param name="volumeUnits" select="'l'"/>
          <xsl:with-param name="distanceUnits" select="'m'"/>
          <xsl:with-param name="temperatureUnits" select="'C'"/>
          <xsl:with-param name="pressureUnits" select="'bar'"/>
          <xsl:with-param name="massUnits" select="'kg'"/>
        </xsl:call-template>
      </xsl:otherwise>
    </xsl:choose>

    <xsl:apply-templates select="dive|trip/dive">
      <xsl:with-param name="cylinders" select="$cylinders"/>
    </xsl:apply-templates>
  </xsl:template>

  <!-- Suppress printing of divesite notes -->
  <xsl:template match="divesites/site/notes"/>

  <xsl:template match="dive">
    <xsl:param name="cylinders"/>

    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="@number"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="@date"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="@time"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="substring-before(@duration, ' ')"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value">
        <xsl:choose>
          <xsl:when test="$units = 1">
            <xsl:value-of select="format-number(substring-before(@sac, ' ') * 0.035315, '#.##')"/>
          </xsl:when>
          <xsl:otherwise>
            <xsl:value-of select="substring-before(@sac, ' ')"/>
          </xsl:otherwise>
        </xsl:choose>
      </xsl:with-param>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:choose>
      <xsl:when test="divecomputer[1]/depth/@mean|divecomputer[1]/depth/@max != ''">
        <xsl:apply-templates select="divecomputer[1]/depth"/>
      </xsl:when>
      <xsl:otherwise>
        <xsl:value-of select="$fs"/>
      </xsl:otherwise>
    </xsl:choose>
    <xsl:value-of select="$fs"/>

    <!-- Dive mode: the overall dive mode -->
    <xsl:variable name="overallDiveMode">
      <xsl:call-template name="overallDiveMode"/>
    </xsl:variable>
    <xsl:if test="$overallDiveMode != ''">
      <xsl:call-template name="CsvEscape">
        <xsl:with-param name="value" select="$overallDiveMode"/>
      </xsl:call-template>
    </xsl:if>
    <xsl:value-of select="$fs"/>

    <!-- Air temperature -->
    <xsl:choose>
      <xsl:when test="divetemperature/@air != ''">
        <xsl:call-template name="temperature">
          <xsl:with-param name="temp" select="divetemperature/@air"/>
        </xsl:call-template>
      </xsl:when>
      <xsl:when test="divecomputer[1]/temperature/@air != ''">
        <xsl:call-template name="temperature">
          <xsl:with-param name="temp" select="divecomputer[1]/temperature/@air"/>
        </xsl:call-template>
      </xsl:when>
    </xsl:choose>
    <xsl:value-of select="$fs"/>

    <!-- Water temperature -->
    <xsl:choose>
      <xsl:when test="divetemperature/@water != ''">
        <xsl:call-template name="temperature">
        <xsl:with-param name="temp" select="divetemperature/@water"/>
        </xsl:call-template>
      </xsl:when>
      <xsl:when test="divecomputer[1]/temperature/@water != ''">
        <xsl:call-template name="temperature">
          <xsl:with-param name="temp" select="divecomputer[1]/temperature/@water"/>
        </xsl:call-template>
      </xsl:when>
    </xsl:choose>
    <xsl:value-of select="$fs"/>

    <!-- Cylinders -->
    <xsl:for-each select="cylinder">
      <xsl:call-template name="CsvEscape">
        <xsl:with-param name="value">
          <xsl:choose>
            <xsl:when test="$units = 1">
              <xsl:value-of select="concat(format-number((substring-before(@size, ' ') div 14.7 * 3000) * 0.035315, '#.#'), '')"/>
            </xsl:when>
            <xsl:otherwise>
              <xsl:value-of select="substring-before(@size, ' ')"/>
            </xsl:otherwise>
          </xsl:choose>
        </xsl:with-param>
      </xsl:call-template>
      <xsl:value-of select="$fs"/>

      <!-- AI-generated (Claude) -->
      <xsl:variable name="sensorstart">
        <xsl:call-template name="tankSensorPressure">
          <xsl:with-param name="dc" select="../divecomputer[1]"/>
          <xsl:with-param name="cylinder" select="position() - 1"/>
        </xsl:call-template>
      </xsl:variable>
      <xsl:variable name="sensorend">
        <xsl:call-template name="tankSensorPressure">
          <xsl:with-param name="dc" select="../divecomputer[1]"/>
          <xsl:with-param name="cylinder" select="position() - 1"/>
          <xsl:with-param name="last" select="true()"/>
        </xsl:call-template>
      </xsl:variable>
      <xsl:call-template name="CsvEscape">
        <xsl:with-param name="value">
          <xsl:choose>
            <xsl:when test="@start != ''">
              <xsl:call-template name="ConvertPressure">
                <xsl:with-param name="pressureBar" select="@start"/>
              </xsl:call-template>
            </xsl:when>
            <xsl:when test="substring-before($sensorstart, ' ') > 0">
              <xsl:call-template name="ConvertPressure">
                <xsl:with-param name="pressureBar" select="$sensorstart"/>
              </xsl:call-template>
            </xsl:when>
            <xsl:otherwise>
              <xsl:value-of select="''"/>
            </xsl:otherwise>
          </xsl:choose>
        </xsl:with-param>
      </xsl:call-template>
      <xsl:value-of select="$fs"/>

      <xsl:call-template name="CsvEscape">
        <xsl:with-param name="value">
          <xsl:choose>
            <xsl:when test="@end != ''">
              <xsl:call-template name="ConvertPressure">
                <xsl:with-param name="pressureBar" select="@end"/>
              </xsl:call-template>
            </xsl:when>
            <xsl:when test="substring-before($sensorend, ' ') > 0">
              <xsl:call-template name="ConvertPressure">
                <xsl:with-param name="pressureBar" select="$sensorend"/>
              </xsl:call-template>
            </xsl:when>
            <xsl:otherwise>
              <xsl:value-of select="''"/>
            </xsl:otherwise>
          </xsl:choose>
        </xsl:with-param>
      </xsl:call-template>
      <xsl:value-of select="$fs"/>

      <xsl:call-template name="CsvEscape">
        <xsl:with-param name="value" select="substring-before(@o2, '%')"/>
      </xsl:call-template>
      <xsl:value-of select="$fs"/>

      <xsl:call-template name="CsvEscape">
        <xsl:with-param name="value" select="substring-before(@he, '%')"/>
      </xsl:call-template>
      <xsl:value-of select="$fs"/>
    </xsl:for-each>

    <xsl:if test="count(cylinder) &lt; $cylinders">
      <xsl:call-template name="printEmptyCylinders">
        <xsl:with-param name="count" select="$cylinders - count(cylinder)"/>
      </xsl:call-template>
    </xsl:if>

    <xsl:choose>
      <!-- Old location format -->
      <xsl:when test="location != ''">
        <xsl:apply-templates select="location"/>
        <xsl:if test="string-length(location) = 0">
          <xsl:value-of select="$fs"/>
        </xsl:if>
      </xsl:when>
      <!-- Format with dive site managemenet -->
      <xsl:otherwise>
        <xsl:call-template name="CsvEscape">
          <xsl:with-param name="value">
            <xsl:if test="string-length(@divesiteid) > 0">
              <xsl:variable name="uuid" select="@divesiteid"/>
              <xsl:value-of select="//divesites/site[@uuid = $uuid]/@name"/>
            </xsl:if>
          </xsl:with-param>
        </xsl:call-template>
        <xsl:value-of select="$fs"/>
        <xsl:call-template name="CsvEscape">
          <xsl:with-param name="value">
            <xsl:if test="string-length(@divesiteid) > 0">
              <xsl:variable name="uuid" select="@divesiteid"/>
              <xsl:value-of select="//divesites/site[@uuid = $uuid]/@gps"/>
            </xsl:if>
          </xsl:with-param>
        </xsl:call-template>
      </xsl:otherwise>
    </xsl:choose>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="divemaster"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="buddy"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="suit"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="@rating"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="@visibility"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="notes"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>

    <xsl:variable name="trimmedweightlist">
      <xsl:for-each select="weightsystem">
        <weight>
          <xsl:value-of select="substring-before(@weight, ' ')"/>
        </weight>
      </xsl:for-each>
    </xsl:variable>
    <xsl:if test="weightsystem">
      <xsl:call-template name="CsvEscape">
        <xsl:with-param name="value">
          <xsl:choose>
            <xsl:when test="$units = 1">
              <xsl:value-of select="concat(format-number((sum(xt:node-set($trimmedweightlist)/node()) div 0.453592), '#.##'), '')"/>
            </xsl:when>
            <xsl:otherwise>
              <xsl:value-of select="concat(sum(xt:node-set($trimmedweightlist)/node()), '')"/>
            </xsl:otherwise>
          </xsl:choose>
        </xsl:with-param>
      </xsl:call-template>
    </xsl:if>
    <xsl:value-of select="$fs"/>

    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="@tags"/>
    </xsl:call-template>
    <xsl:value-of select="$lf"/>
  </xsl:template>

  <!-- Convert pressure values to the correct units -->
  <xsl:template name="ConvertPressure">
    <xsl:param name="pressureBar"/>
    <xsl:choose>
      <xsl:when test="$units = 1">
        <xsl:value-of select="concat(format-number((substring-before($pressureBar, ' ') * 14.5037738007), '#'), '')"/>
      </xsl:when>
      <xsl:otherwise>
        <xsl:value-of select="substring-before($pressureBar, ' ')"/>
      </xsl:otherwise>
    </xsl:choose>
  </xsl:template>

  <!-- Convert distance values to the correct units -->
  <xsl:template name="ConvertDistance">
    <xsl:param name="distanceM"/>
    <xsl:choose>
      <xsl:when test="$units = 1">
        <xsl:value-of select="concat(format-number((substring-before($distanceM, ' ') div 0.3048), '#.##'), '')"/>
      </xsl:when>
      <xsl:otherwise>
        <xsl:value-of select="format-number(substring-before($distanceM, ' '), '#.##')"/>
      </xsl:otherwise>
    </xsl:choose>
  </xsl:template>

  <!-- Print the header -->
  <xsl:template name="printHeaders">
    <xsl:param name="cylinders"/>
    <xsl:param name="volumeUnits"/>
    <xsl:param name="distanceUnits"/>
    <xsl:param name="temperatureUnits"/>
    <xsl:param name="pressureUnits"/>
    <xsl:param name="massUnits"/>

    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'dive number'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'date'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'time'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'duration [min]'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
            <xsl:with-param name="value" select="concat('sac [', $volumeUnits, '/min]')"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
            <xsl:with-param name="value" select="concat('maxdepth [', $distanceUnits, ']')"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="concat('avgdepth [', $distanceUnits, ']')"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'mode'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="concat('airtemp [', $temperatureUnits, ']')"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="concat('watertemp [', $temperatureUnits, ']')"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>

    <!-- Print cylinder info according to the amount of cylinders in dive -->
    <xsl:call-template name="printCylinderHeaders">
      <xsl:with-param name="index" select="1"/>
      <xsl:with-param name="count" select="$cylinders"/>
      <xsl:with-param name="volumeUnits" select="$volumeUnits"/>
      <xsl:with-param name="pressureUnits" select="$pressureUnits"/>
    </xsl:call-template>

    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'location'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'gps'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'divemaster'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'buddy'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'suit'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'rating'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'visibility'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'notes'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="concat('weight [', $massUnits, ']')"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="'tags'"/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:value-of select="$lf"/>
  </xsl:template>

  <!-- Print the header for cylinders -->
  <xsl:template name="printCylinderHeaders">
    <xsl:param name="index"/>
    <xsl:param name="count"/>
    <xsl:param name="volumeUnits"/>
    <xsl:param name="pressureUnits"/>

    <xsl:if test="$index &lt;= $count">
      <xsl:call-template name="CsvEscape">
              <xsl:with-param name="value" select="concat('cylinder size (', $index, ') [', $volumeUnits, ']')"/>
      </xsl:call-template>
      <xsl:value-of select="$fs"/>
      <xsl:call-template name="CsvEscape">
              <xsl:with-param name="value" select="concat('startpressure (', $index, ') [', $pressureUnits, ']')"/>
      </xsl:call-template>
      <xsl:value-of select="$fs"/>
      <xsl:call-template name="CsvEscape">
              <xsl:with-param name="value" select="concat('endpressure (', $index, ') [', $pressureUnits, ']')"/>
      </xsl:call-template>
      <xsl:value-of select="$fs"/>
      <xsl:call-template name="CsvEscape">
              <xsl:with-param name="value" select="concat('o2 (', $index, ') [%]')"/>
      </xsl:call-template>
      <xsl:value-of select="$fs"/>
      <xsl:call-template name="CsvEscape">
              <xsl:with-param name="value" select="concat('he (', $index, ') [%]')"/>
      </xsl:call-template>
      <xsl:value-of select="$fs"/>

      <xsl:call-template name="printCylinderHeaders">
        <xsl:with-param name="index" select="$index + 1"/>
        <xsl:with-param name="count" select="$count"/>
        <xsl:with-param name="volumeUnits" select="$volumeUnits"/>
        <xsl:with-param name="pressureUnits" select="$pressureUnits"/>
      </xsl:call-template>
    </xsl:if>
  </xsl:template>

  <!-- Depth template -->
  <xsl:template match="divecomputer/depth">
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value">
        <xsl:call-template name="ConvertDistance">
          <xsl:with-param name="distanceM" select="@max"/>
        </xsl:call-template>
      </xsl:with-param>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value">
        <xsl:call-template name="ConvertDistance">
          <xsl:with-param name="distanceM" select="@mean"/>
        </xsl:call-template>
      </xsl:with-param>
    </xsl:call-template>
  </xsl:template>

  <!-- Temperature template -->
  <xsl:template name="temperature">
    <xsl:param name="temp"/>

    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value">
        <xsl:choose>
          <xsl:when test="$units = 1">
            <xsl:if test="substring-before($temp, ' ') > 0">
              <xsl:value-of select="concat(format-number((substring-before($temp, ' ') * 1.8) + 32, '0.0'), '')"/>
            </xsl:if>
          </xsl:when>
          <xsl:otherwise>
            <xsl:value-of select="substring-before($temp, ' ')"/>
          </xsl:otherwise>
        </xsl:choose>
      </xsl:with-param>
    </xsl:call-template>
  </xsl:template>

  <!-- Fill in non-existent cylinder info -->
  <xsl:template name="printEmptyCylinders">
    <xsl:param name="count"/>
    <xsl:if test="$count > 0">
      <xsl:value-of select="$fs"/>
      <xsl:value-of select="$fs"/>
      <xsl:value-of select="$fs"/>
      <xsl:value-of select="$fs"/>
      <xsl:value-of select="$fs"/>
      <xsl:call-template name="printEmptyCylinders">
        <xsl:with-param name="count" select="$count - 1"/>
      </xsl:call-template>
    </xsl:if>
  </xsl:template>

  <!-- Location template -->
  <xsl:template match="location">
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="."/>
    </xsl:call-template>
    <xsl:value-of select="$fs"/>
    <xsl:call-template name="CsvEscape">
      <xsl:with-param name="value" select="@gps"/>
    </xsl:call-template>
  </xsl:template>

  <!-- AI-generated (Claude) -->
  <!-- The overall dive mode of the dive that is the context node. The dive level
       divemode attribute is the overall mode, the XML writer only writes it if it
       differs from the majority of the dive computers. Without it the overall mode is
       the mode of most dive computers (a missing dctype is OC), the first of the
       dive computers wins a tie. Open circuit without an explicit mode is
       written as an empty field, as before. -->
  <xsl:template name="overallDiveMode">
    <xsl:choose>
      <xsl:when test="@divemode != ''">
        <xsl:value-of select="@divemode"/>
      </xsl:when>
      <xsl:when test="divecomputer">
        <xsl:variable name="nCCR" select="count(divecomputer[@dctype = 'CCR'])"/>
        <xsl:variable name="nPSCR" select="count(divecomputer[@dctype = 'PSCR'])"/>
        <xsl:variable name="nFree" select="count(divecomputer[@dctype = 'Freedive'])"/>
        <xsl:variable name="nOC" select="count(divecomputer) - $nCCR - $nPSCR - $nFree"/>
        <xsl:variable name="max1" select="number($nOC &gt; $nCCR) * $nOC + number($nOC &lt;= $nCCR) * $nCCR"/>
        <xsl:variable name="max2" select="number($nPSCR &gt; $nFree) * $nPSCR + number($nPSCR &lt;= $nFree) * $nFree"/>
        <xsl:variable name="max" select="number($max1 &gt; $max2) * $max1 + number($max1 &lt;= $max2) * $max2"/>
        <xsl:call-template name="firstDiveModeWithCount">
          <xsl:with-param name="index" select="1"/>
          <xsl:with-param name="count" select="$max"/>
          <xsl:with-param name="nOC" select="$nOC"/>
          <xsl:with-param name="nCCR" select="$nCCR"/>
          <xsl:with-param name="nPSCR" select="$nPSCR"/>
          <xsl:with-param name="nFree" select="$nFree"/>
        </xsl:call-template>
      </xsl:when>
    </xsl:choose>
  </xsl:template>

  <!-- The mode of the first dive computer from index on, whose mode has the given count.
       This is the winner of a tie. Nothing is written for open circuit. -->
  <xsl:template name="firstDiveModeWithCount">
    <xsl:param name="index"/>
    <xsl:param name="count"/>
    <xsl:param name="nOC"/>
    <xsl:param name="nCCR"/>
    <xsl:param name="nPSCR"/>
    <xsl:param name="nFree"/>
    <xsl:variable name="dctype" select="string(divecomputer[position() = $index]/@dctype)"/>
    <xsl:variable name="modeCount">
      <xsl:choose>
        <xsl:when test="$dctype = 'CCR'"><xsl:value-of select="$nCCR"/></xsl:when>
        <xsl:when test="$dctype = 'PSCR'"><xsl:value-of select="$nPSCR"/></xsl:when>
        <xsl:when test="$dctype = 'Freedive'"><xsl:value-of select="$nFree"/></xsl:when>
        <xsl:otherwise><xsl:value-of select="$nOC"/></xsl:otherwise>
      </xsl:choose>
    </xsl:variable>
    <xsl:choose>
      <xsl:when test="$modeCount = $count">
        <xsl:if test="$dctype = 'CCR' or $dctype = 'PSCR' or $dctype = 'Freedive'">
          <xsl:value-of select="$dctype"/>
        </xsl:if>
      </xsl:when>
      <xsl:when test="$index &lt; count(divecomputer)">
        <xsl:call-template name="firstDiveModeWithCount">
          <xsl:with-param name="index" select="$index + 1"/>
          <xsl:with-param name="count" select="$count"/>
          <xsl:with-param name="nOC" select="$nOC"/>
          <xsl:with-param name="nCCR" select="$nCCR"/>
          <xsl:with-param name="nPSCR" select="$nPSCR"/>
          <xsl:with-param name="nFree" select="$nFree"/>
        </xsl:call-template>
      </xsl:when>
    </xsl:choose>
  </xsl:template>

</xsl:stylesheet>
