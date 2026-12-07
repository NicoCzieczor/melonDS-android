package me.magnum.melonds

import me.magnum.melonds.domain.model.Version
import org.junit.Assert.assertEquals
import org.junit.Assert.fail
import org.junit.Test

class VersionTest {
    @Test
    fun testEqualVersions() {
        val version1 = Version(Version.ReleaseType.ALPHA, 1, 1, 0)
        val version2 = Version(Version.ReleaseType.ALPHA, 1, 1, 0)

        assert(version1 == version2)
    }

    @Test
    fun testPatchDifference() {
        val lowest = Version(Version.ReleaseType.ALPHA, 1, 1, 0)
        val highest = Version(Version.ReleaseType.ALPHA, 1, 1, 1)

        assert(lowest < highest)
    }

    @Test
    fun testMinorDifference() {
        val lowest = Version(Version.ReleaseType.ALPHA, 1, 0, 1)
        val highest = Version(Version.ReleaseType.ALPHA, 1, 1, 0)

        assert(lowest < highest)
    }

    @Test
    fun testMajorDifference() {
        val lowest = Version(Version.ReleaseType.ALPHA, 1, 1, 1)
        val highest = Version(Version.ReleaseType.ALPHA, 2, 0, 0)

        assert(lowest < highest)
    }

    @Test
    fun testReleaseTypeDifference() {
        val alpha = Version(Version.ReleaseType.ALPHA, 1, 0, 0)
        val beta = Version(Version.ReleaseType.BETA, 1, 0, 0)
        val final = Version(Version.ReleaseType.FINAL, 1, 0, 0)

        assert(alpha < beta)
        assert(beta < final)
    }

    @Test
    fun testAlphaToString() {
        val version = Version(Version.ReleaseType.ALPHA, 1, 0, 0)

        assertEquals("alpha-1.0.0", version.toString())
    }

    @Test
    fun testBetaToString() {
        val version = Version(Version.ReleaseType.BETA, 1, 0, 0)

        assertEquals("beta-1.0.0", version.toString())
    }

    @Test
    fun testFinalToString() {
        val version = Version(Version.ReleaseType.FINAL, 1, 0, 0)

        assertEquals("1.0.0", version.toString())
    }

    @Test
    fun testAlphaFromString() {
        val version = Version.fromString("alpha-1.2.3")

        assertEquals(Version.ReleaseType.ALPHA, version.type)
        assertEquals(1, version.major)
        assertEquals(2, version.minor)
        assertEquals(3, version.patch)
    }

    @Test
    fun testBetaFromString() {
        val version = Version.fromString("beta-3.2.1")

        assertEquals(Version.ReleaseType.BETA, version.type)
        assertEquals(3, version.major)
        assertEquals(2, version.minor)
        assertEquals(1, version.patch)
    }

    @Test
    fun testFinalFromString() {
        val version = Version.fromString("1.2.3")

        assertEquals(Version.ReleaseType.FINAL, version.type)
        assertEquals(1, version.major)
        assertEquals(2, version.minor)
        assertEquals(3, version.patch)
    }

    @Test
    fun testNightlyFromString() {
        val version = Version.fromString("nightly-release")

        assertEquals(Version.Nightly, version)
    }

    // PokéHub: eigene App-Version (versionName) lesen
    @Test
    fun testAppVersionNameFromCi() {
        assertEquals(Version(Version.ReleaseType.FINAL, 0, 6, 0), Version.fromAppVersionName("0.6.0 (af442e1) GH"))
        assertEquals(Version(Version.ReleaseType.FINAL, 0, 6, 12), Version.fromAppVersionName("0.6.12 (1234567) PS"))
    }

    @Test
    fun testAppVersionNameLocal() {
        assertEquals(Version(Version.ReleaseType.FINAL, 0, 6, 1), Version.fromAppVersionName("0.6.1 GH"))
        assertEquals(Version(Version.ReleaseType.FINAL, 0, 6, 1), Version.fromAppVersionName("0.6.1"))
        assertEquals(Version(Version.ReleaseType.FINAL, 1, 2, 0), Version.fromAppVersionName("1.2"))
    }

    @Test
    fun testAppVersionNameUpstreamFormat() {
        assertEquals(Version(Version.ReleaseType.BETA, 2, 0, 1), Version.fromAppVersionName("beta 2.0.1 GH"))
        assertEquals(Version(Version.ReleaseType.ALPHA, 1, 9, 0), Version.fromAppVersionName("Alpha 1.9.0"))
    }

    @Test
    fun testAppVersionNameAgainstReleaseTag() {
        val installed = Version.fromAppVersionName("0.6.0 (af442e1) GH")
        assert(Version.fromString("0.6.1") > installed)
        assert(Version.fromString("0.7.0") > installed)
        assert(!(Version.fromString("0.6.0") > installed))
        assert(!(Version.fromString("0.6.1") > Version.fromAppVersionName("0.6.1 (abcdef0) GH")))
    }

    @Test
    fun testInvalidAppVersionName() {
        try {
            Version.fromAppVersionName("GH")
            fail("Did not throw")
        } catch (e: Exception) {
        }
    }

    @Test
    fun testInvalidFromString() {
        try {
            Version.fromString("wrong-1.2.3")
            fail("Did not throw")
        } catch (e: Exception) {
        }
    }
}